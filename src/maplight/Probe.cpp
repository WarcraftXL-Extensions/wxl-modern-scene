// SPDX-License-Identifier: GPL-3.0-or-later
// MapLightProbe (see Probe.hpp).

#include "maplight/Probe.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <format>

namespace scene::maplight
{
    namespace
    {
        uint64_t Mix(uint64_t v)
        {
            v ^= v >> 33;
            v *= 0xFF51AFD7ED558CCDull;
            v ^= v >> 33;
            v *= 0xC4CEB9FE1A85EC53ull;
            v ^= v >> 33;
            return v;
        }

        uint64_t NowMs()
        {
            return static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
        }

        /// The draw's sphere to a 16th of a yard: the same caller and sphere are the same draw.
        uint64_t Quantum(float v) { return static_cast<uint64_t>(static_cast<int64_t>(std::lround(v * 16.0f))); }
    }

    ProbeCount DrawProbe::Take()
    {
        const ProbeCount out = m_count;
        m_count = {};
        return out;
    }

    bool DrawProbe::Note(Kind kind, const Lighting& lighting, const Pool& pool, uint32_t frame, const Vec3& camera, std::string& line)
    {
        const uint32_t count = std::min(lighting.count, 4u);
        DrawState now;
        now.frame = frame;
        now.count = count;
        now.camera = camera;
        uint64_t sign = 0x9E3779B97F4A7C15ull;
        for (uint32_t i = 0; i < count; ++i)
        {
            const SceneLight* l = lighting.lights[i];
            sign = Mix(sign ^ reinterpret_cast<uintptr_t>(l));
            KeptLight& k = now.lights[i];
            k.position = l->position;
            k.id = pool.Owns(l) ? static_cast<int64_t>(pool.made[pool.IndexOf(l)].seed) : -1;
        }
        now.kept = sign;
        const uint64_t key = Mix(Mix(Mix(Mix(static_cast<uint64_t>(kind)) ^ Quantum(lighting.centre.x)) ^ Quantum(lighting.centre.y)) ^
                                 Quantum(lighting.centre.z)) ^ Quantum(lighting.radius);
        if (m_draws.size() > 200000)
            m_draws.clear();
        auto [it, added] = m_draws.try_emplace(key, now);
        if (added)
            return false;
        DrawState& before = it->second;
        if (before.frame == frame)
            return false; // asked again in the same frame (a multi-pass chunk): the frame's first call stands
        bool told = false;
        if (before.frame + 1 == frame)
        {
            const size_t k = static_cast<size_t>(kind);
            ++m_count.compared[k];
            if (before.kept != now.kept)
            {
                ++m_count.changed[k];
                const uint64_t tick = NowMs();
                if (tick / 60000 != m_minute)
                {
                    m_minute = tick / 60000;
                    m_detailsThisMinute = 0;
                }
                const float nearby = 60.0f + lighting.radius;
                if (tick - m_lastDetail >= 1000 && m_detailsThisMinute < 30 && Distance2(camera, lighting.centre) < nearby * nearby)
                {
                    m_lastDetail = tick;
                    ++m_detailsThisMinute;
                    const auto describe = [](const KeptLight* lights, uint32_t n) {
                        if (!n)
                            return std::string("none");
                        std::string out;
                        for (uint32_t i = 0; i < n; ++i)
                        {
                            if (i)
                                out += ", ";
                            if (lights[i].id >= 0)
                                out += std::format("map #{}", lights[i].id);
                            else
                                out += std::format("client light at ({:.1f} {:.1f} {:.1f})", lights[i].position.x, lights[i].position.y,
                                                   lights[i].position.z);
                        }
                        return out;
                    };
                    line = std::format("{} at ({:.1f} {:.1f} {:.1f}) radius {:.1f}: the lights changed from the frame before, the "
                                       "camera moved {:.2f} yards since; before: {}; now: {}",
                                       kKindName[k], lighting.centre.x, lighting.centre.y, lighting.centre.z, lighting.radius,
                                       std::sqrt(Distance2(camera, before.camera)), describe(before.lights, before.count),
                                       describe(now.lights, now.count));
                    told = true;
                }
            }
        }
        before = now;
        return told;
    }
}
