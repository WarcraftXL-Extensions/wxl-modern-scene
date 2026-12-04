// SPDX-License-Identifier: GPL-3.0-or-later
// The retail zone lights as the client's zone light blends: what the service's polygons tell AddZoneLight, the weight
// BlendZoneLight gives them, and the log line's gate and text.

#include "Check.hpp"
#include "LightTestSupport.hpp"

#include "light/ZoneLights.hpp"

#include <cstdint>
#include <string>

namespace
{
    using check::Check;
    using namespace lighttest;
    using namespace scene::light;

    WXL_ZoneLightHit g_hits[8];
    uint32_t g_hitCount = 0;
    uint32_t __cdecl FakeZoneLights(int, const float*, float, WXL_ZoneLightHit* out, uint32_t max)
    {
        const uint32_t n = g_hitCount < max ? g_hitCount : max;
        for (uint32_t i = 0; i < n; ++i)
            out[i] = g_hits[i];
        return n;
    }

    void Zones()
    {
        WXL_LightApi api{};
        api.structSize = sizeof api;
        api.apiVersion = 3;
        api.ZoneLightsAt = &FakeZoneLights;
        const float pos[3] = {0, 0, 0};
        ZoneBlend blends[kMaxZoneLights];

        g_hits[0] = {2601, 13507, 6464, 80.0f};
        g_hits[1] = {2603, 13509, 6466, -20.0f};
        g_hits[2] = {2600, 13506, 6463, -50.0f};
        g_hitCount = 3;
        uint32_t n = ZoneBlends(api, 2706, pos, blends);
        Check(n == 2 && blends[0].lightId == 13507 && Near(blends[0].blend, 130.0f) && blends[1].lightId == 13509 && Near(blends[1].blend, 30.0f),
              "a zone light is told as 50 + yards inside; fifty yards outside is left out (the client's distance - 50 < 0)");
        Check(Near(BlendWeight(130.0f), 1.0f) && Near(BlendWeight(100.0f), 1.0f) && Near(BlendWeight(50.0f), 0.5f) && Near(BlendWeight(30.0f), 0.3f) &&
                  Near(BlendWeight(0.0f), 0.0f),
              "BlendZoneLight's weight: blend / 100, 1 from 100");
        g_hitCount = 0;
        Check(ZoneBlends(api, 2706, pos, blends) == 0, "no zone light over the place: none told");
        api.ZoneLightsAt = nullptr;
        Check(ZoneBlends(api, 2706, pos, blends) == 0, "a table without ZoneLightsAt (an older table): none told");

        // The log: one line a second, on a change of the sets.
        LogGate gate;
        Check(gate.Allow(1, 1000), "the first line is told");
        Check(!gate.Allow(1, 5000), "the same sets: not told again");
        Check(!gate.Allow(2, 1500), "a change within a second: held back");
        Check(gate.Allow(2, 2100), "...told once the second has passed");
        ZoneBlend two[2] = {{2601, 13507, 6464, 80.0f, 130.0f}, {2600, 13506, 6463, 10.0f, 60.0f}};
        Check(ActiveKey(two, 2, 0) != ActiveKey(two, 1, 0) && ActiveKey(two, 0, 0) != ActiveKey(two, 1, 0), "the key follows the sets");
        const std::string line = DescribeActive(two, 2, 6412);
        Check(line.find("active set 6464 (Light 13507, zone 2601) weight 100% over global set 6412") != std::string::npos &&
                  line.find("also set 6463 (Light 13506, zone 2600) weight 60%") != std::string::npos,
              "the line names the active set, its weight and the others");
        Check(DescribeActive(two, 0, 6412) == "light: active set 6412 (global light) weight 100%", "no zone light: the global set");
    }
}

int main()
{
    Zones();
    return check::Finish();
}
