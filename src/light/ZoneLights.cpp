// SPDX-License-Identifier: GPL-3.0-or-later
// The retail zone lights as the client's zone light blends (no client code: the tests link it).

#include "light/ZoneLights.hpp"

#include <algorithm>
#include <cstdio>

namespace scene::light
{
    float BlendWeight(float blend)
    {
        const float fade = (100.0f - blend) * 0.0099999998f;
        if (fade <= 0.0f)
            return 1.0f;
        return std::max(0.0f, 1.0f - fade);
    }

    uint32_t ZoneBlends(const WXL_LightApi& api, int mapId, const float pos[3], ZoneBlend (&out)[kMaxZoneLights])
    {
        if (!api.ZoneLightsAt)
            return 0;
        WXL_ZoneLightHit hits[kMaxZoneLights];
        const uint32_t found = api.ZoneLightsAt(mapId, pos, kZoneMargin, hits, kMaxZoneLights);
        uint32_t count = 0;
        for (uint32_t i = 0; i < found && i < kMaxZoneLights; ++i)
        {
            // FindAndAddZoneLight: distance - 50 < 0 (the distance negative inside), told as 50 - that.
            const float blend = kZoneMargin + hits[i].depth;
            if (blend <= 0.0f)
                continue;
            out[count++] = {hits[i].zoneId, hits[i].lightId, hits[i].paramsId, hits[i].depth, blend};
        }
        return count;
    }

    std::string DescribeActive(const ZoneBlend* blends, uint32_t count, uint32_t globalParamsId)
    {
        char line[256];
        if (!count)
        {
            std::snprintf(line, sizeof line, "light: active set %u (global light) weight 100%%", globalParamsId);
            return line;
        }
        // The strongest first: the set that decides the colours.
        uint32_t best = 0;
        for (uint32_t i = 1; i < count; ++i)
            if (blends[i].blend > blends[best].blend)
                best = i;
        std::snprintf(line, sizeof line, "light: active set %u (Light %u, zone %u) weight %d%% over global set %u",
                      blends[best].paramsId, blends[best].lightId, blends[best].zoneId,
                      static_cast<int>(BlendWeight(blends[best].blend) * 100.0f + 0.5f), globalParamsId);
        std::string text(line);
        for (uint32_t i = 0; i < count; ++i)
        {
            if (i == best)
                continue;
            std::snprintf(line, sizeof line, "; also set %u (Light %u, zone %u) weight %d%%", blends[i].paramsId,
                          blends[i].lightId, blends[i].zoneId, static_cast<int>(BlendWeight(blends[i].blend) * 100.0f + 0.5f));
            text += line;
        }
        return text;
    }

    uint64_t ActiveKey(const ZoneBlend* blends, uint32_t count, uint32_t globalParamsId)
    {
        uint64_t key = 1469598103934665603ull ^ globalParamsId;
        for (uint32_t i = 0; i < count; ++i)
            key = (key ^ blends[i].paramsId) * 1099511628211ull;
        return key * 1099511628211ull + count;
    }
}
