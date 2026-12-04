// SPDX-License-Identifier: GPL-3.0-or-later
// The view's end on retail maps (see ViewDistance.hpp).

#include "fog/ViewDistance.hpp"

#include "fog/ViewFog.hpp"

#include <wxl/Log.hpp>
#include <wxl/game/World.hpp>
#include <wxl/offsets/CMap.hpp>
#include <wxl/offsets/World.hpp>

#include <cmath>

namespace scene::fog::view
{
    namespace
    {
        namespace off = wxl::offsets;

        float g_distance = 0.0f;                // RetailViewDistance; 0 (the client's own) until Configure
        float g_client = 0.0f;                  // the client's own far clip
        float g_written = -1.0f;                // what was last left in World::s_farClip
        bool g_lowered = false;

        float Raw() { return *reinterpret_cast<const float*>(off::World::s_farClip); }

        const char* MapName()
        {
            const char* name = reinterpret_cast<const char*>(off::CMap::mapName);
            return name && name[0] ? name : "?";
        }

        void Set(float yards, const char* why)
        {
            const float before = Raw();
            wxl::game::world::SetFarClip(yards);
            g_written = Raw();
            wxl::Log::Info("fog: view distance: map {}: the client's far clip {:.0f} -> {:.0f} yards ({}; the client's own {:.0f})",
                           MapName(), before, g_written, why, g_client);
        }
    }

    void Configure(float distance)
    {
        g_distance = ViewDistanceOf(distance);
    }

    void Update(bool retail)
    {
        const float now = Raw();
        if (!std::isfinite(now) || now <= 0.0f)
            return;
        // A value that was not written here is the client's (the map's load, the variable).
        if (now != g_written)
        {
            g_client = now;
            g_lowered = false;
            g_written = now;
        }
        const float want = WantedFarClip(retail, g_distance, g_client);
        if (want < now - 0.5f)
        {
            g_lowered = true;
            Set(want, "RetailViewDistance on a retail map");
        }
        else if (g_lowered && want > now + 0.5f)
        {
            // Given back at once: more than 10 yards up shows the client's loading screen once, as raising the variable does.
            Set(want, retail ? "RetailViewDistance raised" : "not a retail map or RetailViewDistance 0: the client's own back");
            g_lowered = want < g_client;
        }
    }

    float FarClip()
    {
        const float now = Raw();
        return std::isfinite(now) && now > 1.0f && now < 100000.0f ? now : 0.0f;
    }

    bool Cut() { return g_lowered; }

    float ClientFarClip() { return g_client; }
}
