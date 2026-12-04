// SPDX-License-Identifier: GPL-3.0-or-later
// The retail lighting state written as the client's CurrentLight: the colours and curves as the tables hold them, retail's
// zeros (sun, clouds, shadow, water, sky) turned into what the 3.3.5 client draws well, and the choice of a set through
// the service's table (a stand-in).

#include "Check.hpp"
#include "LightTestSupport.hpp"

#include "light/LightBands.hpp"

#include <cstdint>
#include <cstring>

namespace
{
    using check::Check;
    using namespace lighttest;
    using namespace scene::light;

    void Zeros()
    {
        CurrentLight out{};
        const WXL_LightState s = SampleState();
        Check(FillBands(s, Params(6412), out), "a state with colours is written");
        Check(Is(out.m_diffuse, 0x5e99c6) && Is(out.m_ambient, 0x1a3855), "direct and ambient are the table's, exact");
        Check(Is(out.m_skyColors[5], 0x00536f), "the fog colour is the sixth sky colour");
        bool seamless = true;
        for (int i = 0; i < 5; ++i)
            seamless = seamless && Is(out.m_skyColors[i], 0x00536f);
        Check(seamless, "sky colours at 0 take the fog's colour (the dome meets the fog)");
        Check(out.m_shadowOpacity.r == kDefaultShadowOpacity && out.m_shadowOpacity.a == 0xFF,
              "shadow at 0: the client's usual opacity 0x4D, not none");
        Check(out.m_sunCloudColors[0].b == 255 && out.m_sunCloudColors[0].r == 0x79 && out.m_sunCloudColors[0].g == 0xC5,
              "sun at 0: the direct light at full brightness (strongest channel 255, same hue)");
        Check(Is(out.m_sunCloudColors[1], 0x5e99c6), "cloud light at 0: the direct light");
        Check(out.m_sunCloudColors[2].r == 0 && out.m_sunCloudColors[3].r == 0, "cloud shades keep their 0");
        Check(Is(out.m_waterColors[0], 0x1e303e) && Is(out.m_waterColors[1], 0x001317), "given water colours kept");

        WXL_LightState black = s;
        black.oceanClose = black.oceanFar = black.riverClose = black.riverFar = {};
        CurrentLight dry{};
        FillBands(black, Params(6412), dry);
        Check(Is(dry.m_waterColors[1], 0x00536f) && dry.m_waterColors[0].b == 0x43 && dry.m_waterColors[0].g == 0x32,
              "water at 0: far = fog colour, near = 60% of it (not black)");

        // Fog: FogEnd as given, the start fraction FogScaler in (0, 0.999) else 0.2.
        Check(Near(out.m_fogEnd, 6500.0f) && Near(out.m_fogStartMul, 0.1f), "fog end 6500 yards, start fraction 0.1");
        WXL_LightState f = s;
        f.fogEnd = 0.0f;
        f.mainFogEndDist = 300.0f;
        f.fogScaler = -0.01f;
        Check(Near(FogEndYards(f), 300.0f) && Near(FogStartFraction(f), 0.2f),
              "no FogEnd: MainFogEndDist; a scaler outside (0, 0.999): 0.2");
        f.mainFogEndDist = 0.0f;
        f.fogDensity = 5.0f;
        Check(Near(FogEndYards(f), 200.0f), "no distance: 1000 / FogDensity yards (5: 200)");
        f.fogDensity = 0.0f;
        Check(Near(FogEndYards(f), 1500.0f), "no distance, no density: 1500 yards");
        f.fogDensity = 100.0f;
        Check(Near(FogEndYards(f), 40.0f), "the density distance is held to 40 yards at least");

        Check(Near(out.m_fogRate, 1.0f) && Near(out.m_floatBand2, 1.0f) && Near(out.m_floatBand4, 0.95f) && Near(out.m_floatBand5, 1.0f),
              "the client's constant bands: fog rate 1, 1, 0.95, 1");
        Check(Near(out.m_glow, 0.25f) && Near(out.m_waterShallowAlpha, 0.5f), "glow and water alphas from LightParams");
        Check(out.m_skyboxes[0].m_id == 0 && Near(out.m_skyboxes[0].m_weight, 1.0f) && Near(out.m_cloudWeight, 1.0f),
              "no skybox for a set without one (LightSkyboxID 0)");

        LightParamsRec withSky = Params(6412);
        withSky.m_lightSkyboxID = 440;
        withSky.m_cloudTypeID = 3;
        CurrentLight skyOut{};
        FillBands(s, withSky, skyOut);
        Check(skyOut.m_skyboxes[0].m_id == 440 && skyOut.m_cloudTypeId == 3, "the skybox and cloud type are the record's");

        // A state that lights nothing, or no state, leaves the client's own bands.
        CurrentLight untouched{};
        std::memset(&untouched, 0x5A, sizeof untouched);
        const CurrentLight copy = untouched;
        WXL_LightState dark{};
        dark.valid = 1;
        Check(!FillBands(dark, Params(6412), untouched) && std::memcmp(&untouched, &copy, sizeof copy) == 0,
              "a valid state with black direct and ambient: refused, nothing written");
        WXL_LightState none = s;
        none.valid = 0;
        Check(!FillBands(none, Params(6412), untouched), "an invalid state: refused");
    }

    // The service's table, a stand-in: one set.
    WXL_LightState g_set;
    uint32_t g_asked = 0;
    float g_askedTime = 0;
    int __cdecl FakeEvaluate(uint32_t id, float time, WXL_LightState* out)
    {
        g_asked = id;
        g_askedTime = time;
        if (id != 6412)
        {
            *out = WXL_LightState{};
            return 0;
        }
        *out = g_set;
        return 1;
    }

    void Selection()
    {
        g_set = SampleState();
        WXL_LightApi api{};
        api.structSize = sizeof api;
        api.apiVersion = 2;
        api.EvaluateParams = &FakeEvaluate;
        CurrentLight out{};
        Check(BandsFor(api, 1440, Params(6412), out) && g_asked == 6412 && Near(g_askedTime, 1440.0f),
              "the client's set 6412 is retail set 6412 (ids 1:1), at the time the client passes");
        Check(!BandsFor(api, 0, Params(5000), out) && g_asked == 5000,
              "a retail set the tables lack: refused, the client's bands follow");
        Check(!BandsFor(api, 0, Params(3), out) && g_asked == 3, "set 3 (the death set, the client's row on a retail map) is asked as 3");
        g_set = WXL_LightState{};
        g_set.valid = 1;
        CurrentLight black{};
        Check(!BandsFor(api, 0, Params(6412), black) && BandsFor(api, 0, Params(6412), black, {}, true) &&
                  black.m_diffuse.r == 0 && black.m_ambient.r == 0,
              "a state that lights nothing: refused, unless kept (a set the retail rows gave has no band of the client's)");
        g_set = SampleState();
        LightParamsRec lit = Params(6412);
        lit.m_highlightSky = 1;
        Check(BandsFor(api, 0, lit, out) && Near(out.m_highlightSky, 1.0f),
              "the highlight is the record's integer, converted to a float");
        WXL_LightApi old = api;
        old.EvaluateParams = nullptr;
        Check(!BandsFor(old, 0, Params(6412), out), "a table without EvaluateParams: refused");
    }
}

int main()
{
    Zeros();
    Selection();
    return check::Finish();
}
