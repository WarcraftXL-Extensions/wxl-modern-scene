// SPDX-License-Identifier: GPL-3.0-or-later
// The bands and zone lights against the retail tables themselves: map 2706's sets at a few times of day against the values
// the wxl-db2 extension decodes, and the polygons that light four districts of that map. Needs the wxl-db2 sources at
// configure time (WXL_DB2_SOURCE, no default) and, at run time, a folder holding DBFilesClient\ with the retail Light,
// LightData, LightParams, LightSkybox, ZoneLight and ZoneLightPoint tables (WXL_DB2_LIGHT_ROOT, no default). Without
// either the test is skipped (exit code 77).

#include "Check.hpp"
#include "LightTestSupport.hpp"

#include "light/LightBands.hpp"
#include "light/ZoneLights.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef WXL_LIGHT_DB2
#include "schemas/light/LightStore.hpp"

#include <direct.h>
#endif

namespace
{
    using check::Check;
    using namespace lighttest;
    using namespace scene::light;

#ifdef WXL_LIGHT_DB2
    namespace db2 = wxl_db2::light;
    WXL_LightRgb C(const db2::Rgb& c) { return {c.r, c.g, c.b}; }

    int __cdecl DbEvaluate(uint32_t id, float time, WXL_LightState* out)
    {
        const db2::LightState in = db2::EvaluateSet(id, time);
        *out = WXL_LightState{};
        if (!in.valid)
            return 0;
        out->valid = 1;
        out->direct = C(in.direct);
        out->ambient = C(in.ambient);
        out->skyTop = C(in.skyTop);
        out->skyMiddle = C(in.skyMiddle);
        out->skyBand1 = C(in.skyBand1);
        out->skyBand2 = C(in.skyBand2);
        out->skySmog = C(in.skySmog);
        out->skyFog = C(in.skyFog);
        out->sunColor = C(in.sunColor);
        out->cloudSunColor = C(in.cloudSunColor);
        out->cloudEmissive = C(in.cloudEmissive);
        out->cloudLayer1Ambient = C(in.cloudLayer1Ambient);
        out->cloudLayer2Ambient = C(in.cloudLayer2Ambient);
        out->oceanClose = C(in.oceanClose);
        out->oceanFar = C(in.oceanFar);
        out->riverClose = C(in.riverClose);
        out->riverFar = C(in.riverFar);
        out->shadowOpacity = in.shadowOpacity;
        out->fogEnd = in.fogEnd;
        out->fogScaler = in.fogScaler;
        out->fogDensity = in.fogDensity;
        out->mainFogEndDist = in.mainFogEndDist;
        out->cloudDensity = in.cloudDensity;
        out->glow = in.glow;
        out->highlightSky = in.highlightSky;
        out->waterShallowAlpha = in.waterShallowAlpha;
        out->waterDeepAlpha = in.waterDeepAlpha;
        out->oceanShallowAlpha = in.oceanShallowAlpha;
        out->oceanDeepAlpha = in.oceanDeepAlpha;
        return 1;
    }

    uint32_t __cdecl DbZoneLights(int map, const float* pos, float margin, WXL_ZoneLightHit* out, uint32_t max)
    {
        db2::ZoneHit hits[8];
        const uint32_t n = db2::ZoneLightsAt(map, pos, margin, hits, max < 8 ? max : 8);
        for (uint32_t i = 0; i < n; ++i)
            out[i] = {hits[i].zoneId, hits[i].lightId, hits[i].paramsId, hits[i].depth};
        return n;
    }

    /// Four positions, each in its district's polygon, told to the client's near lights.
    void Districts()
    {
        WXL_LightApi api{};
        api.structSize = sizeof api;
        api.apiVersion = 3;
        api.ZoneLightsAt = &DbZoneLights;
        const struct { float p[3]; uint32_t zone, light, params; const char* what; } spots[] = {
            {{-211.0f, 699.0f, -21.0f}, 2601, 13507, 6464, "(-211, 699) is in the polygon of zone 2601, told with a full blend"},
            {{-379.6f, 795.6f, -29.1f}, 2601, 13507, 6464, "(-379.6, 795.6) is in the polygon of zone 2601"},
            {{430.1f, 158.8f, 13.1f}, 2603, 13509, 6466, "(430.1, 158.8) is in the polygon of zone 2603"},
            {{-108.1f, 399.7f, 4.8f}, 2600, 13506, 6463, "(-108.1, 399.7) is in the polygon of zone 2600"},
        };
        for (const auto& spot : spots)
        {
            ZoneBlend blends[kMaxZoneLights];
            const uint32_t n = ZoneBlends(api, 2706, spot.p, blends);
            bool found = false;
            for (uint32_t i = 0; i < n; ++i)
                found = found || (blends[i].zoneId == spot.zone && blends[i].lightId == spot.light && blends[i].paramsId == spot.params &&
                                  blends[i].blend > 50.0f);
            Check(found, spot.what);
        }
    }

    void Map2706()
    {
        WXL_LightApi api{};
        api.structSize = sizeof api;
        api.apiVersion = 2;
        api.EvaluateParams = &DbEvaluate;
        // Set 6412 is the global light of map 2706 (the client's table holds it under its retail id): the day curve's stamps 0, 600, 720, 1440.
        CurrentLight out{};
        Check(BandsFor(api, 0, Params(6412), out) && Is(out.m_diffuse, 0x81a5ca) && Is(out.m_ambient, 0x3b506a),
              "2706 set 6412 at 0: direct 81a5ca, ambient 3b506a");
        Check(Is(out.m_skyColors[0], 0x1c4c72), "2706 set 6412 at 0: sky top 1c4c72 (the table's)");
        Check(BandsFor(api, 1440, Params(6412), out) && Is(out.m_diffuse, 0x888888) && Is(out.m_ambient, 0x6b92ae),
              "2706 set 6412 at 1440: direct 888888, ambient 6b92ae");
        Check(BandsFor(api, 660, Params(6412), out) && std::abs(static_cast<int>(out.m_diffuse.r) - (0x81 + 0x88) / 2) <= 1,
              "2706 set 6412 at 660: halfway between the stamps 600 and 720");
        Check(BandsFor(api, 0, Params(6412), out) && Near(out.m_glow, 0.25f), "2706 set 6412: glow 0.25 (LightParams)");
        // Every set of 2706: bands are written, never black, whatever the hour.
        const uint32_t sets[] = {6412, 6463, 6464, 6465, 6466, 6470, 6530, 6531, 9, 3};
        bool all = true;
        int written = 0;
        for (uint32_t set : sets)
            for (int time = 0; time < 2880; time += 120)
            {
                CurrentLight c{};
                if (!BandsFor(api, time, Params(set), c))
                    continue;
                ++written;
                all = all && (c.m_diffuse.r || c.m_diffuse.g || c.m_diffuse.b || c.m_ambient.r || c.m_ambient.g || c.m_ambient.b) &&
                      c.m_fogEnd >= 40.0f && c.m_shadowOpacity.r > 0 &&
                      (c.m_sunCloudColors[0].r || c.m_sunCloudColors[0].g || c.m_sunCloudColors[0].b);
            }
        // The fogs the sets get, at noon (time 1440), for the log of the run: density, fitted start fraction and rate, gap.
        for (uint32_t set : sets)
        {
            WXL_LightState st;
            if (!api.EvaluateParams(set, 1440.0f, &st)) continue;
            ClientFog fogNow;
            fogNow.calibrated = true;
            fogNow.farClip = 1277.0f;
            const FogBands fb = CalibratedFog(st, fogNow);
            std::printf("     set %u: FogEnd %.0f density %.1f -> start %.2f rate %.2f band end %.0f gap %.3f\n", set, st.fogEnd, st.fogDensity,
                        fb.startMul, fb.rate, fb.end, fb.error);
        }
        std::printf("     %d bands written for 2706's sets\n", written);
        Check(written > 0 && all, "2706's sets at every hour: lit (direct or ambient), a fog distance, a shadow opacity, a sun colour");
    }
#endif
}

int main()
{
    constexpr int kSkipped = 77;
#ifdef WXL_LIGHT_DB2
    const char* root = std::getenv("WXL_DB2_LIGHT_ROOT");
    if (!root || !*root || _chdir(root) != 0)
    {
        std::printf("skipped: the retail values need WXL_DB2_LIGHT_ROOT\n");
        return kSkipped;
    }
    Map2706();
    Districts();
    return check::Finish();
#else
    std::printf("skipped: built without the wxl-db2 sources (WXL_DB2_SOURCE)\n");
    return kSkipped;
#endif
}
