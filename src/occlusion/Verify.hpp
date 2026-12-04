// SPDX-License-Identifier: GPL-3.0-or-later
// The check of the answers, with no device: the boxes called hidden this frame, a few of them a frame drawn as
// occlusion queries against the depth that holds this frame's occluders, the results read back frames later without
// waiting, and the keys of the boxes found seen handed back to the channel that asked. The device side is behind
// QueryPort; the tests drive a stand-in.

#pragma once

#include <wxl/abi/SceneOcclusion.h>

#include <cstdint>
#include <deque>
#include <vector>

namespace scene::occlusion
{
    /// What the verifier needs of the device: a query around the draw of a box, and its result.
    class QueryPort
    {
    public:
        virtual ~QueryPort() = default;
        /// Starts a query; false when none is free. `handle` names it until it is read or dropped.
        virtual bool Begin(uint32_t& handle) = 0;
        /// Draws the box between Begin and End.
        virtual void Draw(const float boxMin[3], const float boxMax[3]) = 0;
        virtual void End(uint32_t handle) = 0;
        /// 1: done, `pixels` drawn; 0: not done yet; -1: lost (the query is given back either way when not 0).
        virtual int Read(uint32_t handle, uint32_t& pixels) = 0;
        /// The query is given up on: the port may reuse it.
        virtual void Drop(uint32_t handle) = 0;
    };

    class Verifier
    {
    public:
        static constexpr uint32_t kMaxCandidates = 8192; ///< hidden boxes remembered a frame
        static constexpr uint32_t kMaxInFlight   = 128;  ///< queries not read back yet
        static constexpr uint32_t kGiveUpFrames  = 60;   ///< a query not done after this many frames is dropped
        static constexpr uint32_t kMaxMissed     = 1024; ///< keys kept per channel until taken

        /// A new frame: last frame's candidates are forgotten.
        void NewFrame();
        /// A box called hidden this frame, to be checked if `key` is not 0.
        void Candidate(uint32_t channel, uint32_t key, const float boxMin[3], const float boxMax[3]);
        /// Draws up to `budget` of this frame's candidates as queries (taking turns over the frames, so every candidate
        /// is drawn in time when the same boxes stay hidden). Returns how many were issued.
        uint32_t Issue(QueryPort& port, uint32_t budget, uint32_t frame);
        /// Reads the queries that are done. A box with pixels drawn is a miss: counted, its key kept for its channel.
        void Poll(QueryPort& port, uint32_t frame);
        /// The device was lost: the queries in flight are gone.
        void Lost();

        uint32_t Take(uint32_t channel, uint32_t* keys, uint32_t capacity);

        uint32_t InFlight() const { return static_cast<uint32_t>(m_inFlight.size()); }
        uint32_t Candidates() const { return static_cast<uint32_t>(m_candidates.size()); }
        const WXL_OcclusionChannelStats& Channel(uint32_t channel) const { return m_channels[channel < WXL_OCCLUSION_CHANNELS ? channel : 0]; }
        WXL_OcclusionChannelStats& Channel(uint32_t channel) { return m_channels[channel < WXL_OCCLUSION_CHANNELS ? channel : 0]; }
        /// The largest number of pixels a missed box drew (since the start).
        uint32_t WorstPixels() const { return m_worstPixels; }
        uint32_t GivenUp() const { return m_givenUp; }

    private:
        struct Candidate_
        {
            uint32_t channel, key;
            float    min[3], max[3];
        };
        struct Pending
        {
            uint32_t handle, channel, key, frame;
        };

        std::vector<Candidate_>     m_candidates;
        std::deque<Pending>         m_inFlight;
        std::vector<uint32_t>       m_missed[WXL_OCCLUSION_CHANNELS];
        WXL_OcclusionChannelStats   m_channels[WXL_OCCLUSION_CHANNELS] = {};
        uint32_t                    m_turn = 0;
        uint32_t                    m_worstPixels = 0;
        uint32_t                    m_givenUp = 0;
    };
}
