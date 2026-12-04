// SPDX-License-Identifier: GPL-3.0-or-later
// The map lights as the scene holds them: the map made, the colours of the frame, the counts (see State.hpp).

#include "maplight/State.hpp"

#include <algorithm>
#include <cstring>

namespace scene::maplight
{
    State& State::Instance()
    {
        static State instance;
        return instance;
    }

    void State::Configure(const Options& options)
    {
        if (!options.probe)
            m_probe.Forget();
        m_config = options;
    }

    void State::NextChoiceStamp()
    {
        if (++m_choiceStamp == 0)
            m_choiceStamp = 1;
        ++m_cost.stamps;
    }

    MapInfo State::Load(const std::string& name, const File* file)
    {
        MapInfo info;
        info.name = name;
        info.hasFile = file != nullptr;
        m_loaded = true;
        m_name = name;
        m_pool = nullptr;
        m_animations.clear();
        m_animated = 0;
        m_mapDraws = {};
        ++m_generation;
        NextChoiceStamp(); // the kept choices are of the lights made before
        m_probe.Forget();
        if (!file)
            return info;
        info.version = file->version;
        info.points = file->points.size();
        info.spots = file->spots.size();
        info.animations = file->animations.size();
        const Plan plan = MakePlan(*file);
        std::memcpy(info.skipped, plan.skipped, sizeof info.skipped);
        info.made = plan.kept.size();
        info.animated = plan.animated;
        m_animations = file->animations;
        m_animated = plan.animated;
        auto& pools = m_pools[name];
        for (const auto& p : pools)
            if (p->Matches(plan))
                m_pool = p.get();
        if (!m_pool)
        {
            std::unique_ptr<Pool> pool = MakePool(plan);
            if (pool)
            {
                pools.push_back(std::move(pool));
                m_pool = pools.back().get();
            }
        }
        if (m_pool)
            info.cellShift = m_pool->reach.Shift();
        return info;
    }

    void State::Unload()
    {
        m_loaded = false;
        m_name.clear();
        m_pool = nullptr;
        m_animations.clear();
        m_animated = 0;
        ++m_generation;
        NextChoiceStamp();
        m_probe.Forget();
    }

    bool State::Frame(float dayProgression, double seconds, const Vec3& camera)
    {
        ++m_frame;
        ++m_cost.frames;
        m_camera = camera;
        const float scale = Scale(dayProgression);
        if (!m_scaleKnown || std::memcmp(&scale, &m_scale, sizeof scale) != 0)
        {
            if (m_scaleKnown)
                NextChoiceStamp(); // a new scale is another choice
            m_scale = scale;
            m_scaleKnown = true;
        }
        if (!m_pool)
            return false;
        const bool wrote = Colours(seconds);
        if (wrote)
            ++m_cost.colourFrames;
        return wrote;
    }

    // The lights' colour: the file's, the scale and the flicker. Written only on a frame whose colours can differ from the frame
    // before's (another pool or another map made, another scale, the flicker on or just stopped): otherwise each light already
    // holds its made colour times the same scale, the same floats.
    bool State::Colours(double seconds)
    {
        Pool& pool = *m_pool;
        const float scale = m_scale;
        const bool flickers = m_config.flicker && m_animated != 0;
        const bool changed = &pool != m_coloured || std::memcmp(&scale, &m_colouredScale, sizeof scale) != 0 || flickers ||
                             m_colouredFlicker;
        if (changed)
        {
            m_coloured = &pool;
            m_colouredScale = scale;
            m_colouredFlicker = flickers;
            ++m_colourStamp;
        }
        // A new map made gives the same pool again (its lights kept from the map's last visit): written again under it.
        if (!changed && m_colouredGeneration == m_generation)
            return false;
        m_colouredGeneration = m_generation;
        for (size_t i = 0; i < pool.made.size(); ++i)
        {
            const Made& m = pool.made[i];
            float k = scale;
            if (m_config.flicker && m.animation >= 0 && static_cast<size_t>(m.animation) < m_animations.size())
                k *= Flicker(m_animations[static_cast<size_t>(m.animation)], static_cast<float>(seconds), m.seed);
            pool.lights[i].colour = {m.colour.x * k, m.colour.y * k, m.colour.z * k};
        }
        return true;
    }

    bool State::SkipsTerrainChoice() const
    {
        return m_config.terrainSkipChoice && m_chunkSeen && m_frame - m_chunkFrame <= kChunkRecent;
    }

    void State::NoteDraw(Kind kind, const Lighting& lighting, const Tally& tally, uint32_t candidates)
    {
        const uint32_t count = std::min(lighting.count, 4u);
        uint32_t mine = 0;
        for (uint32_t i = 0; i < count; ++i)
            mine += m_pool && m_pool->Owns(lighting.lights[i]) ? 1 : 0;
        const size_t k = static_cast<size_t>(kind);
        for (DrawCount* c : {&m_draws, &m_mapDraws})
        {
            ++c->draws;
            c->lit += mine ? 1 : 0;
            c->kept += mine;
            c->full += count >= 4 ? 1 : 0;
            c->clientKept += count - mine;
            c->clientDark += tally.dark;
            c->modelDropped += tally.dropped;
            c->offered += tally.offered;
            ++c->kindDraws[k];
            c->kindFull[k] += count >= 4 ? 1 : 0;
            c->kindOver[k] += candidates > 4 ? 1 : 0;
            c->kindLeft[k] += candidates > count ? candidates - count : 0;
        }
    }

    bool State::Probe(Kind kind, const Lighting& lighting, std::string& line)
    {
        return m_pool && m_config.probe && m_probe.Note(kind, lighting, *m_pool, m_frame, m_camera, line);
    }

    Minute State::TakeMinute()
    {
        Minute out;
        out.draws = m_draws;
        out.cost = m_cost;
        out.served = m_served;
        out.chunks = m_chunkCount;
        out.probe = m_probe.Take();
        out.replaced = m_choices.TakeReplaced();
        out.groundReplaced = m_grounds.TakeReplaced();
        m_draws = {};
        m_cost = {};
        m_served = {};
        m_chunkCount = {};
        return out;
    }
}
