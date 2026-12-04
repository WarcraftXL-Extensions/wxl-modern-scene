// SPDX-License-Identifier: GPL-3.0-or-later
// MapLightProbe: what a draw kept, told against the same draw the frame before (the same caller and sphere), to find where a
// draw's lights change from one frame to the next. A diagnostic: off by default. No client code: linked by the DLL and the
// tests.

#pragma once

#include "maplight/Kind.hpp"
#include "maplight/LightFile.hpp"
#include "maplight/Pool.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>

namespace scene::maplight
{
    /// Draws lit again with the same sphere the next frame, by kind, and of them those whose lights changed.
    struct ProbeCount
    {
        uint64_t compared[kKinds] = {}, changed[kKinds] = {};
    };

    class DrawProbe
    {
    public:
        /// Notes the lights `lighting` kept in world frame `frame`, the camera at `camera`. True, with `line` set, when the
        /// draw changed and is near the camera, at most one line a second and 30 a minute.
        bool Note(Kind kind, const Lighting& lighting, const Pool& pool, uint32_t frame, const Vec3& camera, std::string& line);

        /// Every draw forgotten (their lights' pointers are the map's).
        void Forget() { m_draws.clear(); }

        /// The counts since the last call, then zeroed.
        ProbeCount Take();

    private:
        struct KeptLight
        {
            Vec3 position{};
            int64_t id = -1; ///< the file's light id; -1 a client light
        };

        struct DrawState
        {
            uint32_t frame = 0;
            uint64_t kept = 0;
            uint32_t count = 0;
            KeptLight lights[4];
            Vec3 camera{};
        };

        std::unordered_map<uint64_t, DrawState> m_draws;
        ProbeCount m_count;
        uint64_t m_lastDetail = 0;
        uint64_t m_minute = 0;
        uint32_t m_detailsThisMinute = 0;
    };
}
