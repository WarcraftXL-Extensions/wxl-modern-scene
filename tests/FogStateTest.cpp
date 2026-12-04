// SPDX-License-Identifier: GPL-3.0-or-later
// The fog state's own rules, on made-up light states: the opaque distance and the density it stands for, the row of the
// client's fog ramp (its order and the bound of its density), the colour at the opaque distance, the refusals, the light
// state held where the service has none, and the view's end (the distance and where its fog starts).

#include "Check.hpp"
#include "FogTestSupport.hpp"

#include "fog/FogState.hpp"
#include "fog/LightHold.hpp"
#include "fog/ViewFog.hpp"

#include <cmath>
#include <limits>

namespace
{
    using check::Check;
    using namespace fogtest;
    using namespace scene::fog;

    /// The share of the scene the ramp row leaves at view depth z: min(pow(max(row[1] + z row[0], 0), row[2]), 1).
    float RampAt(const FogResult& fog, float z)
    {
        return std::fmin(std::pow(std::fmax(fog.rampRow[1] + z * fog.rampRow[0], 0.0f), fog.rampRow[2]), 1.0f);
    }

    /// A row at the plane's height with a main density of `density` and nothing else: T = exp(-d density 0.001).
    WXL_LightState Flat(float density)
    {
        WXL_LightState s{};
        s.valid = 1;
        s.paramsId = 1;
        s.fogDensity = density;
        s.skyFog = Rgb(0x304050);
        return s;
    }

    void Ramp()
    {
        Check(kRampOrder == 64.0f && kRampMaxDensity == 0.3f && kOpaqueLeft == 0.05f,
              "the ramp's order is 64, its density bound 0.3 a yard, the opaque share 5%");

        const FogResult fog = MakeFog(Row6412(), Camera(0.0f));
        const float opaque = std::log(20.0f) / 0.005f;
        Check(fog.finite && Near(fog.opaqueDistance, opaque, 1.0e-3f) && Near(fog.density, 0.005f, 1.0e-3f),
              "a main density of 5 (0.005 a yard) at the plane: 5% left at ln(20) / 0.005 yards, that density");
        Check(fog.rampValid && !fog.rampRefused && Near(fog.rampRow[0], -fog.density / 64.0f) && fog.rampRow[1] == 1.0f &&
                  fog.rampRow[2] == 64.0f && fog.rampRow[3] == 0.0f,
              "the ramp row is (-density / 64, 1, 64, 0)");
        Check(std::fabs(RampAt(fog, fog.opaqueDistance) - 0.05f) < 0.01f && std::fabs(RampAt(fog, 0.0f) - 1.0f) < 1.0e-6f &&
                  std::fabs(RampAt(fog, 100.0f) / std::exp(-0.5f) - 1.0f) < 0.05f,
              "the ramp leaves about 5% at the opaque distance and follows exp(-density z) near");
        // The colour is the record's at the opaque distance: SkyFog toward EndFog by (distance / 500)^3, here past 500: EndFog.
        Check(Near(fog.colour[0], 0x13 / 255.0f, 1.0e-3f) && Near(fog.colour[2], 0x35 / 255.0f, 1.0e-3f),
              "the colour is the fog's at the opaque distance (past the colour distance: EndFogColor)");

        // The bound: 0.29 a yard is handed on, 0.31 is refused, the opaque distance kept.
        const FogResult dense = MakeFog(Flat(290.0f), Camera(0.0f));
        Check(dense.rampValid && Near(dense.density, 0.29f, 2.0e-3f), "a density of 0.29 a yard is made into a ramp");
        const FogResult tooDense = MakeFog(Flat(310.0f), Camera(0.0f));
        Check(!tooDense.rampValid && tooDense.rampRefused && tooDense.opaqueDistance > 0.0f && Near(tooDense.density, 0.31f, 2.0e-3f) &&
                  tooDense.rampRow[2] == 0.0f && tooDense.colour[0] == 0.0f,
              "a density of 0.31 a yard is refused: no row, no colour, the distance and the density kept");

        // No fog at all: the scene is never down to 5%, the far clip is the answer.
        const FogResult clear = MakeFog(Flat(0.0f), Camera(0.0f));
        Check(Near(clear.opaqueDistance, 1000.0f) && clear.rampValid && Near(clear.density, std::log(20.0f) / 1000.0f, 1.0e-4f),
              "no fog: the opaque distance is the far clip");

        // The view's end ramp makes the fog opaque before it.
        FogScene view = Camera(0.0f);
        view.viewStart = 700.0f, view.viewEnd = 1000.0f;
        const FogResult viewed = MakeFog(Flat(0.0f), view);
        Check(viewed.opaqueDistance > 950.0f && viewed.opaqueDistance < 1000.0f, "the view's end fog: the opaque distance is under its end");
    }

    void Refusals()
    {
        WXL_LightState nan = Flat(5.0f);
        nan.fogDensity = std::numeric_limits<float>::quiet_NaN();
        const FogResult bad = MakeFog(nan, Camera(0.0f));
        Check(!bad.finite && bad.opaqueDistance == 0.0f && bad.density == 0.0f && !bad.rampValid,
              "a record with a value that is not a number makes nothing");

        FogScene noClip = Camera(0.0f);
        noClip.farClip = 0.0f;
        const FogResult none = MakeFog(Row6412(), noClip);
        Check(none.finite && none.opaqueDistance == 0.0f && none.density == 0.0f && !none.rampValid && !none.rampRefused,
              "no far clip: no opaque distance, no density, no ramp");
        noClip.farClip = std::numeric_limits<float>::quiet_NaN();
        Check(MakeFog(Row6412(), noClip).opaqueDistance == 0.0f, "a far clip that is not a number gives no opaque distance, and ends");
    }

    void Hold()
    {
        LightHold hold;
        WXL_LightState s = Row6412();
        Check(hold.Resolve(false, 5, true, s) == LightHold::Source::None && hold.Kept() == nullptr, "nothing held before any state");
        s = Row6412();
        Check(hold.Resolve(true, 5, true, s) == LightHold::Source::Current && hold.Kept() && hold.Kept()->paramsId == 6412,
              "the service's state is kept");
        WXL_LightState empty{};
        Check(hold.Resolve(false, 5, true, empty) == LightHold::Source::Held && empty.valid && empty.paramsId == 6412 &&
                  empty.fogDensity == 5.0f,
              "no answer, the held state of the same map stands in");
        WXL_LightState other{};
        Check(hold.Resolve(false, 6, true, other) == LightHold::Source::None && !other.valid, "another map: none");
        WXL_LightState off{};
        Check(hold.Resolve(false, 5, false, off) == LightHold::Source::None && !off.valid, "the hold off: none");
        WXL_LightState invalid = Row3944();
        invalid.valid = 0;
        Check(hold.Resolve(true, 5, true, invalid) == LightHold::Source::Held && invalid.paramsId == 6412,
              "an answer that is not valid counts as none, and does not replace the held state");
        WXL_LightState second = Row3944();
        hold.Resolve(true, 6, true, second);
        WXL_LightState again{};
        Check(hold.Resolve(false, 6, true, again) == LightHold::Source::Held && again.paramsId == 3944 &&
                  hold.Resolve(false, 5, true, again) == LightHold::Source::None,
              "the held state follows the map of the last answer");
    }

    void View()
    {
        Check(ViewDistanceOf(0.0f) == 0.0f && ViewDistanceOf(-5.0f) == 0.0f && ViewDistanceOf(std::numeric_limits<float>::quiet_NaN()) == 0.0f,
              "RetailViewDistance 0, negative or not a number: the client's own far clip");
        Check(Near(ViewDistanceOf(100.0f), 183.33333f) && ViewDistanceOf(1000.0f) == 1000.0f && Near(ViewDistanceOf(5000.0f), 1583.3334f),
              "the distance is held to what the client accepts (183.33 to 1583.33 yards)");
        Check(WantedFarClip(true, 1000.0f, 1277.0f) == 1000.0f && WantedFarClip(false, 1000.0f, 1277.0f) == 1277.0f &&
                  WantedFarClip(true, 0.0f, 1277.0f) == 1277.0f && WantedFarClip(true, 1000.0f, 800.0f) == 800.0f,
              "the far clip is cut on a retail map, never above the client's own, and left alone elsewhere");

        ViewFogRamp ramp = ViewFogOf(1000.0f, true, 0.7f);
        Check(Near(ramp.start, 700.0f) && ramp.end == 1000.0f, "the view's end fog runs from 0.7 of the far clip to the far clip");
        ramp = ViewFogOf(1000.0f, false, 0.7f);
        Check(ramp.start == 1000.0f && ramp.end == 0.0f, "the fog off: no ramp, it starts at the far clip");
        Check(Near(ViewFogOf(1000.0f, true, 0.0f).start, 700.0f) && Near(ViewFogOf(1000.0f, true, 1.0f).start, 700.0f) &&
                  Near(ViewFogOf(1000.0f, true, 0.5f).start, 500.0f),
              "a share outside 0 to 1 is 0.7");
        ramp = ViewFogOf(0.0f, true, 0.7f);
        ViewFogRamp nan = ViewFogOf(std::numeric_limits<float>::quiet_NaN(), true, 0.7f);
        Check(ramp.start == 0.0f && ramp.end == 0.0f && nan.start == 0.0f && nan.end == 0.0f, "no far clip: no ramp");
    }
}

int main()
{
    Ramp();
    Refusals();
    Hold();
    View();
    return check::Finish();
}
