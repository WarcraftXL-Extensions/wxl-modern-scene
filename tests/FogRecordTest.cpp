// SPDX-License-Identifier: GPL-3.0-or-later
// The fog record a light state makes (fog/RetailFogModel.hpp) against numbers worked out by hand from the disassembly of the
// retail pixel programs (the height fog's listing): the registers' columns, the height factor, the end ramp, the sun fog,
// the colour by distance, the opaque distance, FogHeightCoefficients all 0 read as the line, and the view's end ramp.

#include "Check.hpp"
#include "FogTestSupport.hpp"

#include "fog/RetailFogModel.hpp"

#include <cmath>
#include <cstdint>

namespace
{
    using check::Check;
    using namespace fogtest;
    using namespace scene::fog;

    void Record()
    {
        RecordNotes notes;
        const FogRecord m = RecordOf(Row6412(), Camera(100.0f), &notes);
        const auto& f = m.f;
        Check(Near(f[0][2], 0.005f) && Near(f[4][0], 0.001f), "RecordOf: FogDensity 5 and FogHeightDensity 1 as 0.005 and 0.001 a yard");
        Check(!notes.endGiven && f[0][1] >= kNoDistance, "RecordOf: FogEnd 0 gives no end ramp");
        Check(Near(f[2][2], 1.0f) && Near(f[2][3], 100.0f) && Near(f[3][3], 0.0012f),
              "RecordOf: the height plane at FogHeight 0 from a camera at 100 yards, scaled by FogHeightScaler");
        Check(Near(f[9][0], 0.18884f) && Near(f[9][1], 0.20615f) && Near(f[9][2], 0.61455f) && Near(f[9][3], 0.00125f),
              "RecordOf: FogHeightCoefficients with x^3 first");
        Check(!notes.sunGiven && f[7][0] == 0.0f, "RecordOf: a black SunFogColor (and an angle of 1) is no sun fog");
        Check(notes.endColourGiven && Near(f[6][3], 500.0f) && Near(f[12][2], 1.0f) && Near(f[12][3], 1.0f),
              "RecordOf: EndFogColorDistance 500, the end fog off (f[12].z 1), weight 1");
        Check(Near(f[3][0], 0x18 / 255.0f) && Near(f[4][1], 0x13 / 255.0f) && Near(f[6][2], 0x2A / 255.0f) && Near(f[13][2], 0x79 / 255.0f),
              "RecordOf: SkyFog in f[3].xyz, EndFog in f[4].yzw, FogHeightColor in f[6].xyz, EndFogHeightColor in f[13].xyz");
        WXL_LightState black = Row6412();
        black.endFogColor = {};
        black.fogHeightColor = {};
        const FogRecord b = RecordOf(black, Camera(100.0f));
        Check(Near(b.f[4][1], b.f[3][0]) && Near(b.f[6][0], b.f[3][0]), "RecordOf: a black EndFog or FogHeight colour takes SkyFog's");
    }

    void Height()
    {
        const FogRecord m = RecordOf(Row6412(), Camera(100.0f));
        const float origin[3] = {0, 0, 0};
        Check(Near(Evaluate(m, origin).t, 1.0f), "Evaluate: nothing between the camera and itself");

        // 300 yards away at the camera's height (100 above FogHeight): l.103-113 x = 1 - sat(100 * 0.0012) = 0.88,
        // ht = 1 - sat(0.18884 x^3 + 0.20615 x^2 + 0.61455 x + 0.00125); l.99-102, l.115-120 T = lerp(e^-1.5, e^-0.3, ht).
        const float level[3] = {300, 0, 0};
        const FogSample s = Evaluate(m, level);
        const float x = 0.88f;
        const float ht = 1.0f - (0.18884f * x * x * x + 0.20615f * x * x + 0.61455f * x + 0.00125f);
        const float want = std::exp(-1.5f) + ht * (std::exp(-0.3f) - std::exp(-1.5f));
        Check(Near(s.height, ht, 1.0e-4f) && Near(s.t, want, 1.0e-4f), "Evaluate: 300 yards at 100 above the plane, T = lerp(Tm, Th, ht)");

        // Below the plane (z -50): x = 1, poly 1.0108 saturates, ht = 0, T the main exponential alone.
        const float low[3] = {0, 300, -150};
        const float d = std::sqrt(300.0f * 300.0f + 150.0f * 150.0f);
        const FogSample l = Evaluate(m, low);
        Check(l.height == 0.0f && Near(l.t, std::exp(-d * 0.005f), 1.0e-4f), "Evaluate: under the height plane, ht 0 and T = exp(-d FogDensity)");
        Check(Evaluate(m, low).t < Evaluate(m, level).t, "Evaluate: denser low (FogDensity 5) than high (FogHeightDensity 1)");

        // The colour (l.178-185): at ht 0, lerp(SkyFog, EndFog, t^3) with t = len / 500.
        const float c = d / 500.0f;
        const float wantR = 0x18 / 255.0f + c * c * c * (0x13 / 255.0f - 0x18 / 255.0f);
        Check(Near(l.colour[0], wantR, 1.0e-4f), "Evaluate: the colour runs from SkyFog to EndFog by (len / EndFogColorDistance)^3");

        // The end ramp (l.114, l.121-123): FogEnd 400, at 350 yards T at most sat((1 - 350 / 400) * 1.428571).
        WXL_LightState ended = Row6412();
        ended.fogEnd = 400.0f;
        ended.fogDensity = 0.0f;
        ended.fogHeightDensity = 0.0f;
        const FogRecord e = RecordOf(ended, Camera(0.0f));
        const float at350[3] = {350, 0, 0};
        Check(Near(Evaluate(e, at350).t, (1.0f - 350.0f / 400.0f) * 1.428571f, 1.0e-4f), "Evaluate: the end ramp, 0 at FogEnd from 0.3 FogEnd");

        // The sun fog (l.186-197): looking straight at the sun with SunFogAngle 0.5, sf = 1: the colour is SunFogColor.
        WXL_LightState sunny = Row6412();
        sunny.sunFogColor = {1.0f, 0.0f, 0.0f};
        sunny.sunFogAngle = 0.5f;
        FogScene scene = Camera(100.0f);
        scene.sunDir[0] = 1.0f, scene.sunDir[1] = 0.0f, scene.sunDir[2] = 0.0f;
        const FogSample sun = Evaluate(RecordOf(sunny, scene), level);
        Check(Near(sun.colour[0], 1.0f, 1.0e-4f) && Near(sun.colour[1], 0.0f, 1.0e-4f), "Evaluate: toward the sun the fog takes SunFogColor");

        // OpaqueDistance: at the plane's height ht is 0 and T = exp(-0.005 d): 5% left at ln(20) / 0.005 yards; a far clip
        // nearer than that is the answer.
        const FogRecord ground = RecordOf(Row6412(), Camera(0.0f));
        Check(Near(OpaqueDistance(ground, 0.05f, 2000.0f), std::log(20.0f) / 0.005f, 1.0e-3f) &&
                  OpaqueDistance(ground, 0.05f, 300.0f) == 300.0f,
              "OpaqueDistance: where 5% is left along the ground, at most the far clip");
    }

    /// FogHeightCoefficients all 0: read as the line, the main density under FogHeight and the height density over it; read
    /// literally (RetailFogLinearHeightCurve off), the height density at every height.
    void ZeroCurve()
    {
        RecordNotes notes;
        const FogRecord m = RecordOf(Row3944(), Camera(100.0f), &notes);
        Check(notes.heightCurveLinear && m.f[9][0] == 0.0f && m.f[9][1] == 0.0f && m.f[9][2] == 1.0f && m.f[9][3] == 0.0f,
              "RecordOf: four zeros read as the line, poly3(x) = x");
        const float level[3] = {300, 0, 0};
        const FogSample s = Evaluate(m, level);
        Check(s.height == 0.0f && Near(s.t, std::exp(-300.0f * 0.002f), 1.0e-4f),
              "Evaluate: 400 yards under FogHeight, ht 0 and T = exp(-d FogDensity)");
        // 800 yards over the plane: x = 1 - sat(800 * 0.000625) = 0.5, ht = 1 - 0.5.
        const FogRecord high = RecordOf(Row3944(), Camera(1300.0f));
        Check(Near(Evaluate(high, level).height, 0.5f, 1.0e-4f), "Evaluate: 800 yards over FogHeight, ht 0.5 by the line");
        Check(OpaqueDistance(m, 0.05f, 1000.0f) == 1000.0f, "OpaqueDistance: under FogHeight, 5% left past ln(20) / 0.002 yards");

        FogScene literal = Camera(100.0f);
        literal.linearHeightCurve = false;
        RecordNotes literalNotes;
        const FogRecord l = RecordOf(Row3944(), literal, &literalNotes);
        Check(!literalNotes.heightCurveLinear && Evaluate(l, level).height == 1.0f, "RecordOf: off, the four zeros as they are, ht 1");
        Check(Near(OpaqueDistance(l, 0.05f, 1000.0f), std::log(20.0f) / 0.04f, 1.0e-3f),
              "OpaqueDistance: off, 5% left at 75 yards (the height density 0.04 a yard everywhere)");

        RecordNotes curveNotes;
        RecordOf(Row6412(), Camera(100.0f), &curveNotes);
        Check(!curveNotes.heightCurveLinear, "RecordOf: a row's own curve kept");
    }

    /// The view's end ramp (ours, f[7].yz): nothing before its start, opaque from its end, half way between at its middle;
    /// the opaque distance it gives is under its end.
    void View()
    {
        WXL_LightState none{};
        none.valid = 1;
        FogScene env;
        env.viewStart = 700.0f, env.viewEnd = 1000.0f;
        env.viewColour[0] = 0.2f, env.viewColour[1] = 0.4f, env.viewColour[2] = 0.8f;
        const FogRecord r = RecordOf(none, env);
        const float before[3] = {500.0f, 0.0f, 0.0f}, middle[3] = {0.0f, 850.0f, 0.0f}, end[3] = {0.0f, 0.0f, 1000.0f};
        Check(std::fabs(Evaluate(r, before).t - 1.0f) < 1.0e-5f && std::fabs(Evaluate(r, middle).t - 0.5f) < 1.0e-4f && Evaluate(r, end).t == 0.0f,
              "ViewRamp: 1 before 700 yards, 0.5 at 850, 0 at 1000");
        const FogSample at = Evaluate(r, end);
        Check(std::fabs(at.colour[0] - 0.2f) < 1.0e-5f && std::fabs(at.colour[2] - 0.8f) < 1.0e-5f,
              "ViewRamp: opaque, the view's own colour");
        const float opaque = OpaqueDistance(r, 0.05f, 1277.0f);
        Check(opaque > 950.0f && opaque < 1000.0f, "ViewRamp: the opaque distance under the view's end");
        const FogRecord off = RecordOf(none, FogScene{});
        Check(off.f[7][2] == 0.0f && Evaluate(off, end).t == 1.0f, "ViewRamp: none without a view end");
    }
}

int main()
{
    Record();
    Height();
    ZeroCurve();
    View();
    return check::Finish();
}
