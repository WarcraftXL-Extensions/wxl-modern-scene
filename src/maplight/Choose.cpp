// SPDX-License-Identifier: GPL-3.0-or-later
// A draw's lights chosen among the map's (see State.hpp).

#include "maplight/State.hpp"

#include <algorithm>

namespace scene::maplight
{
    namespace
    {
        bool Dark(const SceneLight* light)
        {
            return light->colour.x < kDark && light->colour.y < kDark && light->colour.z < kDark;
        }

        /// A light of a model (the client gives it the model's scene); the map's lights have none.
        bool IsModelLight(const SceneLight* light) { return light->scene != nullptr; }
    }

    // The draw's places filled again: the client's kept lights (black ones and model ones left out) and every map light whose
    // reach touches the sphere, the most each gives the draw first.
    //
    // The client's model lights are offered by its selection only when their model was animated this frame, and a model
    // is animated only when it is in the view (or within 10 yards of the camera): a doodad turned out of view takes its light
    // from every draw near it, and gives its place to another light, so what a draw is lit by would follow the camera's
    // direction. They are left out of the world's draws. Assumed: retail lights its maps by the map's light file and not by
    // its doodads' own lights.
    //
    // MapLightChoiceKeep: with no client light left, the choice is a function of the sphere, the map's lights and their
    // scale alone (each light's score is its made brightness times the scale times its level over the sphere: the flicker
    // is not in it), so the choice kept for the very same sphere under the same lights and scale is given without choosing;
    // one in kCheckEvery given is chosen again and compared. With MapLightCost on and the keeping off, the choices are kept
    // all the same and each one found is compared, never given (what the keeping would do, told).
    uint32_t State::Choose(Lighting& lighting, Kind kind, Tally& tally)
    {
        const Pool& pool = *m_pool;
        m_picks.clear();
        const Vec3 c = lighting.centre;
        const float r = lighting.radius;
        const uint32_t count = std::min(lighting.count, 4u);
        for (uint32_t i = 0; i < count; ++i)
        {
            SceneLight* l = lighting.lights[i];
            if (Dark(l))
            {
                ++tally.dark;
                continue;
            }
            if (IsModelLight(l))
            {
                ++tally.dropped;
                continue;
            }
            m_picks.push_back({l, Score({l->position, {l->constant, l->linear, l->quadratic}, Brightness(l->colour)}, c, r),
                               Distance2(l->position, c)});
        }
        const size_t kk = static_cast<size_t>(kind);
        const SceneLight* first = pool.lights.get();
        const bool keeping = m_config.choiceKeep;
        const bool keepable = pool.keepable && (keeping || m_config.cost);
        const bool alone = m_picks.empty();
        const float sphere[4] = {c.x, c.y, c.z, r};
        const KeptChoice* before = nullptr;
        if (keepable && alone)
        {
            ++m_cost.alone[kk];
            before = m_choices.Find(sphere, m_choiceStamp, m_frame);
            if (before)
            {
                ++m_cost.found[kk];
                if (keeping && (++m_choiceGiven % kCheckEvery) != 0)
                {
                    for (uint32_t i = 0; i < before->count; ++i)
                    {
                        lighting.lights[i] = const_cast<SceneLight*>(first + before->light[i]);
                        lighting.distance[i] = before->distance2[i];
                    }
                    lighting.count = before->count;
                    tally.offered = before->offered;
                    ++m_cost.given;
                    return before->offered;
                }
            }
        }
        else if (keepable)
            ++m_cost.withClient[kk];
        pool.reach.Query(c, r, [&](uint32_t i) {
            const SceneLight& l = pool.lights[i];
            // A spot light only through the programs that read its cone: the client's lighting would light all around it.
            if (pool.spot[i] || !Reaches(l.position, pool.ends[i], c, r))
                return;
            ++tally.offered;
            m_picks.push_back({&l, Score({l.position, {l.constant, l.linear, l.quadratic}, pool.brightness[i] * m_scale}, c, r),
                               Distance2(l.position, c)});
        });
        const uint32_t keep = KeepBest(m_picks, 4);
        for (uint32_t i = 0; i < keep; ++i)
        {
            lighting.lights[i] = const_cast<SceneLight*>(static_cast<const SceneLight*>(m_picks[i].light));
            lighting.distance[i] = m_picks[i].distance2;
        }
        lighting.count = keep;
        if (keepable && alone && tally.offered <= 0xFFFF)
        {
            KeptChoice now;
            now.count = static_cast<uint8_t>(keep);
            now.offered = static_cast<uint16_t>(tally.offered);
            for (uint32_t i = 0; i < keep; ++i)
            {
                now.light[i] = static_cast<uint16_t>(pool.IndexOf(static_cast<const SceneLight*>(m_picks[i].light)));
                now.distance2[i] = m_picks[i].distance2;
            }
            const bool same = before && *before == now;
            if (before)
            {
                ++m_cost.checked;
                m_cost.differing += same ? 0 : 1;
            }
            if (!same)
                m_choices.Store(sphere, m_choiceStamp, m_frame) = now;
        }
        return static_cast<uint32_t>(m_picks.size());
    }
}
