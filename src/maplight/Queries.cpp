// SPDX-License-Identifier: GPL-3.0-or-later
// What the wxl.maplight service answers (see State.hpp and the contract, wxl/abi/MapLight.h).

#include "maplight/State.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace scene::maplight
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        uint64_t Nanos(Clock::time_point since)
        {
            return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - since).count());
        }

        Box BoxOf(const float box[6]) { return Box{{box[0], box[1], box[2]}, {box[3], box[4], box[5]}}; }

        Vec3 VecOf(const float v[3]) { return Vec3{v[0], v[1], v[2]}; }

        bool Finite(const float* v, int count)
        {
            for (int i = 0; i < count; ++i)
                if (!std::isfinite(v[i]))
                    return false;
            return true;
        }

        bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

        /// The centre and the half side on x and y of the sphere the reach grid is asked for a box.
        void Sphere(const Box& box, Vec3& centre, float& radius)
        {
            centre = {(box.b.x + box.t.x) * 0.5f, (box.b.y + box.t.y) * 0.5f, (box.b.z + box.t.z) * 0.5f};
            radius = std::max(box.t.x - box.b.x, box.t.y - box.b.y) * 0.5f;
        }
    }

    WXL_MapLightRows State::RowsOf(size_t i, const Vec3& origin) const
    {
        const SceneLight& l = m_pool->lights[i];
        return MakeRows(l.position, origin, m_pool->ends[i], l.colour, {l.constant, l.linear, l.quadratic},
                        m_pool->spot[i] ? &m_pool->cones[i] : nullptr);
    }

    void State::NoteServed(uint64_t nanos, uint32_t lights, bool truncated)
    {
        ++m_served.calls;
        m_served.lights += lights;
        m_served.truncated += truncated ? 1 : 0;
        m_served.nanos += nanos;
        m_served.worst = std::max(m_served.worst, nanos);
    }

    uint32_t State::Gather(const Box& box, uint32_t max)
    {
        const Pool& pool = *m_pool;
        m_picks.clear();
        Vec3 c;
        float radius;
        Sphere(box, c, radius);
        pool.reach.Query(c, radius, [&](uint32_t i) {
            if (ReachesBox(pool.lights[i].position, pool.ends[i], box))
                m_picks.push_back({&pool.lights[i], 0.0f, Distance2(pool.lights[i].position, c)});
        });
        const uint32_t reached = static_cast<uint32_t>(m_picks.size());
        if (reached > max)
        {
            const float r = std::sqrt(Distance2(box.t, c));
            for (Pick& p : m_picks)
            {
                const SceneLight& l = *static_cast<const SceneLight*>(p.light);
                p.score = Score({l.position, {l.constant, l.linear, l.quadratic}, Brightness(l.colour)}, c, r);
            }
            m_picks.resize(KeepBest(m_picks, max));
        }
        return reached;
    }

    uint32_t State::LightsInBox(const float box[6], const float camera[3], WXL_MapLightRows* out, uint32_t max, uint32_t* reached)
    {
        if (reached)
            *reached = 0;
        if (!m_pool || !box || !camera || !out || !max)
            return 0;
        const auto start = Clock::now();
        const uint32_t n = Gather(BoxOf(box), max);
        if (reached)
            *reached = n;
        const Vec3 eye = VecOf(camera);
        for (size_t k = 0; k < m_picks.size(); ++k)
            out[k] = RowsOf(m_pool->IndexOf(static_cast<const SceneLight*>(m_picks[k].light)), eye);
        NoteServed(Nanos(start), static_cast<uint32_t>(m_picks.size()), n > max);
        return static_cast<uint32_t>(m_picks.size());
    }

    uint32_t State::LightsInChunk(const float box[6], const float camera[3], WXL_MapLightRows* out, uint32_t max, uint32_t* reached)
    {
        if (reached)
            *reached = 0;
        if (!box || !camera || !out || !max)
            return 0;
        // The terrain reads its lights here: its own choice among the map lights is not needed while it does.
        m_chunkSeen = true;
        m_chunkFrame = m_frame;
        if (!m_pool)
            return 0;
        const auto start = Clock::now();
        const Box b = BoxOf(box);
        const float square[4] = {box[0], box[1], box[3], box[4]};
        const bool keepable = m_config.terrainKeep && m_pool->keepable && m_generation != 0 && Finite(box, 6);
        const KeptGround* kept = keepable ? m_grounds.Find(square, m_generation, m_frame) : nullptr;
        // A square kept under other heights is another answer: written over, not compared.
        if (kept && !(SameBits(kept->low, box[2]) && SameBits(kept->high, box[5])))
            kept = nullptr;
        const bool given = kept && kept->count <= max && (++m_groundGiven % kCheckEvery) != 0;
        const Vec3 eye = VecOf(camera);
        uint32_t total = 0, count = 0;
        if (given)
        {
            total = count = kept->count;
            for (uint32_t k = 0; k < count; ++k)
                out[k] = RowsOf(kept->light[k], eye);
            ++m_chunkCount.given;
        }
        else
        {
            total = Gather(b, max);
            count = static_cast<uint32_t>(m_picks.size());
            for (uint32_t k = 0; k < count; ++k)
                out[k] = RowsOf(m_pool->IndexOf(static_cast<const SceneLight*>(m_picks[k].light)), eye);
            if (keepable && total <= kKeptGroundLights && total <= max)
            {
                KeptGround now;
                now.low = box[2], now.high = box[5];
                now.count = static_cast<uint16_t>(count);
                for (uint32_t k = 0; k < count; ++k)
                    now.light[k] = static_cast<uint16_t>(m_pool->IndexOf(static_cast<const SceneLight*>(m_picks[k].light)));
                const bool same = kept && *kept == now;
                if (kept)
                {
                    ++m_chunkCount.checked;
                    m_chunkCount.differing += same ? 0 : 1;
                }
                else
                    ++m_chunkCount.made;
                if (!same)
                    m_grounds.Store(square, m_generation, m_frame) = now;
            }
            else
            {
                m_chunkCount.past += keepable ? 1 : 0;
                if (kept)
                {
                    // A kept ground now reached by more lights than can be kept: never on one map's lights.
                    ++m_chunkCount.checked;
                    ++m_chunkCount.differing;
                }
            }
        }
        if (reached)
            *reached = total;
        ++m_chunkCount.chunks;
        m_chunkCount.lights += count;
        m_chunkCount.maxLights = std::max<uint64_t>(m_chunkCount.maxLights, total);
        m_chunkCount.truncated += total > max ? 1 : 0;
        NoteServed(Nanos(start), count, total > max);
        return count;
    }

    uint32_t State::LightsNear(const float centre[3], float radius, const float origin[3], WXL_MapLightRows* out, uint32_t max,
                               uint32_t* reached)
    {
        if (reached)
            *reached = 0;
        if (!m_pool || !centre || !origin || !out || !max || !(radius > 0.0f) || !Finite(centre, 3) || !std::isfinite(radius))
            return 0;
        const auto start = Clock::now();
        const Pool& pool = *m_pool;
        const Vec3 c = VecOf(centre);
        const Box box{{c.x - radius, c.y - radius, c.z - radius}, {c.x + radius, c.y + radius, c.z + radius}};
        m_picks.clear();
        pool.reach.Query(c, radius, [&](uint32_t i) {
            const SceneLight& l = pool.lights[i];
            if (Brightness(l.colour) <= kDark)
                return;
            if (ReachesBox(l.position, pool.ends[i], box))
                m_picks.push_back({&l, 0.0f, Distance2(l.position, c)});
        });
        const uint32_t total = static_cast<uint32_t>(m_picks.size());
        if (reached)
            *reached = total;
        // The nearest first; two at one distance in the map's order.
        const auto nearer = [](const Pick& a, const Pick& b) {
            return a.distance2 != b.distance2 ? a.distance2 < b.distance2 : a.light < b.light;
        };
        if (total > max)
        {
            std::partial_sort(m_picks.begin(), m_picks.begin() + max, m_picks.end(), nearer);
            m_picks.resize(max);
        }
        else
            std::sort(m_picks.begin(), m_picks.end(), nearer);
        const Vec3 eye = VecOf(origin);
        for (size_t k = 0; k < m_picks.size(); ++k)
            out[k] = RowsOf(pool.IndexOf(static_cast<const SceneLight*>(m_picks[k].light)), eye);
        NoteServed(Nanos(start), static_cast<uint32_t>(m_picks.size()), total > max);
        return static_cast<uint32_t>(m_picks.size());
    }

    uint32_t State::SharedLights(WXL_MapLightRows* out, uint32_t max, uint32_t* frame)
    {
        if (frame)
            *frame = m_frame;
        if (!out || !max)
            return 0;
        if (!m_sharedMade || m_sharedFrame != m_frame || m_sharedGeneration != m_generation)
        {
            m_shared.assign(WXL_MAP_LIGHT_SHARED_MAX, WXL_MapLightRows{});
            const float eye[3] = {m_camera.x, m_camera.y, m_camera.z};
            const float zero[3] = {0.0f, 0.0f, 0.0f};
            const uint32_t n = LightsNear(eye, WXL_MAP_LIGHT_SHARED_RANGE, zero, m_shared.data(), WXL_MAP_LIGHT_SHARED_MAX, nullptr);
            m_shared.resize(n);
            m_sharedFrame = m_frame;
            m_sharedGeneration = m_generation;
            m_sharedMade = true;
        }
        const uint32_t n = std::min<uint32_t>(max, static_cast<uint32_t>(m_shared.size()));
        std::copy_n(m_shared.begin(), n, out);
        return n;
    }

    uint32_t State::Lamps(const float box[6], WXL_MapLightLamp* out, uint32_t max, uint32_t* reached)
    {
        if (reached)
            *reached = 0;
        if (!m_pool || !box || !Finite(box, 6))
            return 0;
        const auto start = Clock::now();
        const Pool& pool = *m_pool;
        const Box b = BoxOf(box);
        Vec3 c;
        float radius;
        Sphere(b, c, radius);
        m_indices.clear();
        pool.reach.Query(c, radius, [&](uint32_t i) {
            if (ReachesBox(pool.lights[i].position, pool.ends[i], b))
                m_indices.push_back(i);
        });
        // The map's own order: what is summed over them is summed in the same order for the same box.
        std::sort(m_indices.begin(), m_indices.end());
        const uint32_t total = static_cast<uint32_t>(m_indices.size());
        if (reached)
            *reached = total;
        if (!out || !max)
            return 0;
        const uint32_t n = std::min(total, max);
        for (uint32_t k = 0; k < n; ++k)
        {
            const uint32_t i = m_indices[k];
            const SceneLight& l = pool.lights[i];
            WXL_MapLightLamp lamp{};
            lamp.position[0] = l.position.x, lamp.position[1] = l.position.y, lamp.position[2] = l.position.z;
            lamp.end = pool.ends[i];
            lamp.colour[0] = pool.made[i].colour.x, lamp.colour[1] = pool.made[i].colour.y, lamp.colour[2] = pool.made[i].colour.z;
            lamp.start = pool.starts[i];
            lamp.constant = l.constant, lamp.linear = l.linear, lamp.quadratic = l.quadratic;
            if (pool.spot[i])
            {
                const Cone& cone = pool.cones[i];
                lamp.flags = WXL_MAP_LIGHT_LAMP_SPOT;
                lamp.direction[0] = cone.direction.x, lamp.direction[1] = cone.direction.y, lamp.direction[2] = cone.direction.z;
                lamp.cosInner = cone.cosInner, lamp.cosOuter = cone.cosOuter;
            }
            lamp.id = pool.made[i].seed;
            out[k] = lamp;
        }
        NoteServed(Nanos(start), n, total > max);
        return n;
    }
}
