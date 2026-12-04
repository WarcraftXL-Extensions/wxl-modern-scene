// SPDX-License-Identifier: GPL-3.0-or-later
// The retail fog in the client's terms (FogModel.hpp): CalcFogRate, the retail curve, the ramp fitted to it, the fog colour,
// and what FillBands writes with it.

#include "Check.hpp"
#include "LightTestSupport.hpp"

#include "light/LightBands.hpp"

#include <algorithm>
#include <cmath>

namespace
{
    using check::Check;
    using namespace lighttest;
    using namespace scene::light;

    ClientFog Calibrated(float farClip = 1277.0f, int mode = 1)
    {
        ClientFog c;
        c.calibrated = true;
        c.farClip = farClip;
        c.mode = mode;
        return c;
    }

    /// The row of a retail main set: FogEnd 0, FogDensity d, FogScaler s.
    WXL_LightState Row(float density, float scaler = 0.0f)
    {
        WXL_LightState s = SampleState();
        s.fogEnd = 0.0f;
        s.fogDensity = density;
        s.fogScaler = scaler;
        return s;
    }

    void Fog()
    {
        // CalcFogRate as the decompiled client has it: range = min(farClip, 700) - 200; the rate from 1.5 to 7.
        Check(Near(ClientFogRate(0.0f, 0.0f, 1277.0f), 7.0f) && Near(ClientFogRate(0.0f, 500.0f, 1277.0f), 1.5f) &&
                  Near(ClientFogRate(0.0f, 250.0f, 1277.0f), 4.25f) && Near(ClientFogRate(0.2f, 250.0f, 1277.0f), 4.8f) &&
                  Near(ClientFogRate(0.0f, 900.0f, 1277.0f), 1.5f) && Near(ClientFogRate(0.0f, 250.0f, 500.0f), 1.5f + (1.0f - 250.0f / 300.0f) * 5.5f),
              "ClientFogRate is CalcFogRate: range 500 (far clip capped at 700), 7 at no distance, 1.5 from the range up");

        // The retail curve: exp(-(d - start) * FogDensity * unit), the end ramp when FogEnd is given.
        WXL_LightState s = Row(5.0f);
        Check(Near(RetailTransmittance(s, 0.0f), 1.0f) && Near(RetailTransmittance(s, 200.0f), std::exp(-1.0f), 1e-4f) &&
                  RetailTransmittance(s, 1000.0f) < 0.01f,
              "the main exponential: density 5 leaves e^-1 at 200 yards (the density unit 0.001 per yard is a guess)");
        s.mainFogStartDist = 100.0f;
        s.fogStartOffset = 50.0f;
        Check(Near(RetailTransmittance(s, 150.0f), 1.0f) && Near(RetailTransmittance(s, 350.0f), std::exp(-1.0f), 1e-4f),
              "the fog starts at MainFogStartDist + FogStartOffset");
        WXL_LightState e = Row(0.05f);
        e.fogEnd = 1000.0f;
        Check(Near(RetailTransmittance(e, 1000.0f), 0.0f) && Near(RetailTransmittance(e, 500.0f), (1.0f - 0.5f) * 1.428571f, 1e-3f) &&
                  RetailTransmittance(e, 100.0f) > 0.85f,
              "the end ramp: 0 at FogEnd, (1 - d / FogEnd) * 1.428571 under the exponential (0.3 FogEnd starts it)");
        Check(Near(RetailTransmittance(Row(0.0f), 5000.0f), 1.0f), "no density and no FogEnd: no fog");

        // The fit: the client's ramp nearest the retail curve.
        const ClientFog client = Calibrated();
        const FogBands f5 = CalibratedFog(Row(5.0f), client);
        Check(f5.guessed && f5.error < 0.08f && f5.rate >= 1.5f && f5.rate <= 7.0f && f5.startMul >= 0.0f && f5.end >= 27.78f,
              "density 5: a ramp within 0.08 (root mean square) of the exponential, rate and start in the client's ranges");
        // The fitted ramp, drawn as the client draws it, against the curve at a few distances.
        const float startYards = 1277.0f * f5.startMul;
        const auto ramp = [&](float d) { return std::min(std::pow(std::max((1277.0f - d) / (1277.0f - startYards), 0.0f), f5.rate), 1.0f); };
        Check(Near(ramp(200.0f), RetailTransmittance(Row(5.0f), 200.0f), 0.12f) && Near(ramp(600.0f), RetailTransmittance(Row(5.0f), 600.0f), 0.08f) &&
                  Near(ramp(1200.0f), RetailTransmittance(Row(5.0f), 1200.0f), 0.05f),
              "the fitted ramp follows the exponential at 200, 600 and 1200 yards");
        // The band end really makes the fitted rate once CalcColors has run (the inversion of CalcFogRate).
        Check(Near(ClientFogRate(f5.startMul, f5.end, 1277.0f), f5.rate, 0.01f) && Near(f5.rate, f5.rate), "the band end gives the client the fitted rate");
        // Denser fog fits a steeper ramp; a thinner one a flatter one.
        const FogBands thin = CalibratedFog(Row(1.0f), client), thick = CalibratedFog(Row(6.0f), client);
        Check(thick.rate > f5.rate - 1e-3f && f5.rate > thin.rate - 1e-3f && thick.startMul <= thin.startMul + 0.2f,
              "denser fog, steeper rate (densities 1, 5, 6)");
        // A row with FogEnd: the ramp pulls the curve in; the fit follows it.
        WXL_LightState w = Row(4.5f);
        w.fogEnd = 600.0f;
        const FogBands fw = CalibratedFog(w, client);
        Check(fw.error < 0.12f && fw.rate > CalibratedFog(Row(4.5f), client).rate - 1e-3f, "a row with FogEnd 600: fitted, steeper than without");
        // Fog mode 0 (no rate): a linear ramp to the distance where the curve is down to 5%.
        const FogBands m0 = CalibratedFog(Row(5.0f), Calibrated(1277.0f, 0));
        Check(m0.guessed && Near(m0.rate, 1.0f) && RetailTransmittance(Row(5.0f), m0.end) < 0.06f && m0.end < 1277.0f,
              "fog mode 0: no rate, the end where the retail curve is under 5%");
        // The same input twice gives the same bands (the cache).
        const FogBands again = CalibratedFog(Row(5.0f), client);
        Check(Near(again.end, f5.end) && Near(again.startMul, f5.startMul) && Near(again.rate, f5.rate), "the fit is cached by its inputs");

        // The colour: the sky fog colour toward EndFogColor by t^3, weighted by the fog at each distance.
        WXL_LightState c = Row(5.0f);
        c.skyFog = Rgb(0x368daf);
        c.endFogColor = Rgb(0x131d35);
        c.endFogColorDistance = 500.0f;
        const WXL_LightRgb mixed = FogColourAt(c, f5, client);
        Check(mixed.r < 0x36 / 255.0f + 1e-3f && mixed.r > 0x13 / 255.0f - 1e-3f && mixed.b < 0xaf / 255.0f + 1e-3f && mixed.b > 0x35 / 255.0f - 1e-3f,
              "the fog colour lies between the sky fog colour and EndFogColor");
        // Fog at 5 close to the camera (e-fold at 200 yards), the colour's cube still small there: nearer the sky fog colour.
        const WXL_LightRgb light = FogColourAt(c, f5, client);
        WXL_LightState thickState = c;
        thickState.fogDensity = 1.0f;
        const WXL_LightRgb thinMix = FogColourAt(thickState, f5, client);
        Check(thinMix.r < light.r + 1e-4f, "thinner fog, farther weight: nearer EndFogColor than a thick fog");
        c.endFogColorDistance = 0.0f;
        Check(Near(FogColourAt(c, f5, client).r, 0x36 / 255.0f, 1e-3f), "no EndFogColorDistance: the fog colour alone");
        c.endFogColorDistance = 500.0f;
        c.endFogColor = {};
        Check(Near(FogColourAt(c, f5, client).r, 0x36 / 255.0f, 1e-3f), "no EndFogColor: the fog colour alone");
        ClientFog off = client;
        off.calibrated = false;
        c.endFogColor = Rgb(0x131d35);
        Check(Near(FogColourAt(c, f5, off).r, 0x36 / 255.0f, 1e-3f), "not calibrated: the fog colour alone");

        // Through FillBands: the bands the client gets.
        WXL_LightState d = Row(4.0f);
        d.endFogColor = Rgb(0x25794f);
        d.endFogColorDistance = 500.0f;
        CurrentLight out{};
        FillBands(d, Params(6412), out, client);
        const FogBands fd = CalibratedFog(d, client);
        Check(Near(out.m_fogEnd, fd.end) && Near(out.m_fogStartMul, fd.startMul) &&
                  Near(ClientFogRate(out.m_fogStartMul, out.m_fogEnd, 1277.0f), fd.rate, 0.01f),
              "FillBands, calibrated: the fitted band end and start fraction");
        CurrentLight oldOut{};
        FillBands(d, Params(6412), oldOut);
        Check(Near(oldOut.m_fogEnd, 250.0f) && Near(oldOut.m_fogStartMul, 0.2f), "FillBands, not calibrated: the first native light's fog (1000 / 4 yards, start 0.2)");
    }
}

int main()
{
    Fog();
    return check::Finish();
}
