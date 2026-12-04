// SPDX-License-Identifier: GPL-3.0-or-later

#include "occlusion/Verify.hpp"

#include <algorithm>

namespace scene::occlusion
{
    void Verifier::NewFrame()
    {
        m_candidates.clear();
    }

    void Verifier::Candidate(uint32_t channel, uint32_t key, const float boxMin[3], const float boxMax[3])
    {
        if (!key || channel >= WXL_OCCLUSION_CHANNELS || m_candidates.size() >= kMaxCandidates) return;
        Candidate_ c{ channel, key, { boxMin[0], boxMin[1], boxMin[2] }, { boxMax[0], boxMax[1], boxMax[2] } };
        m_candidates.push_back(c);
    }

    uint32_t Verifier::Issue(QueryPort& port, uint32_t budget, uint32_t frame)
    {
        const uint32_t count = static_cast<uint32_t>(m_candidates.size());
        if (!count || !budget) return 0;
        const uint32_t take = std::min({ budget, count, kMaxInFlight - std::min(kMaxInFlight, InFlight()) });
        uint32_t issued = 0;
        // Taking turns: this frame starts where the last one stopped (modulo this frame's count).
        const uint32_t start = m_turn % count;
        for (uint32_t k = 0; k < take; ++k)
        {
            const Candidate_& c = m_candidates[(start + k) % count];
            uint32_t handle = 0;
            if (!port.Begin(handle)) break;
            port.Draw(c.min, c.max);
            port.End(handle);
            m_inFlight.push_back({ handle, c.channel, c.key, frame });
            ++issued;
        }
        m_turn = start + issued;
        return issued;
    }

    void Verifier::Poll(QueryPort& port, uint32_t frame)
    {
        // Queries end in the order they were issued; a done one may still follow one that is not, so look at all.
        for (auto it = m_inFlight.begin(); it != m_inFlight.end();)
        {
            uint32_t pixels = 0;
            const int state = port.Read(it->handle, pixels);
            if (state == 0)
            {
                if (frame - it->frame > kGiveUpFrames)
                {
                    ++m_givenUp;
                    port.Drop(it->handle);
                    it = m_inFlight.erase(it);
                    continue;
                }
                ++it;
                continue;
            }
            if (state > 0)
            {
                WXL_OcclusionChannelStats& stats = m_channels[it->channel];
                ++stats.verified;
                if (pixels > 0)
                {
                    ++stats.missed;
                    m_worstPixels = std::max(m_worstPixels, pixels);
                    if (m_missed[it->channel].size() < kMaxMissed) m_missed[it->channel].push_back(it->key);
                }
            }
            it = m_inFlight.erase(it);
        }
    }

    void Verifier::Lost()
    {
        m_inFlight.clear();
        m_candidates.clear();
    }

    uint32_t Verifier::Take(uint32_t channel, uint32_t* keys, uint32_t capacity)
    {
        if (channel >= WXL_OCCLUSION_CHANNELS || !keys || !capacity) return 0;
        std::vector<uint32_t>& missed = m_missed[channel];
        const uint32_t n = std::min<uint32_t>(capacity, static_cast<uint32_t>(missed.size()));
        std::copy(missed.begin(), missed.begin() + n, keys);
        missed.erase(missed.begin(), missed.begin() + n);
        return n;
    }
}
