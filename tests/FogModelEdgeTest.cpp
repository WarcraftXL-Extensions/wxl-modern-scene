// SPDX-License-Identifier: GPL-3.0-or-later
// The fog record's edge cases (fog/RetailFogModel.hpp): no density at all, a camera inside the fog with a start before it,
// a point at the camera itself, the sun fog turned off, and a far clip under 1 or not a number.

#include "Check.hpp"
#include "FogTestSupport.hpp"

#include "fog/FogState.hpp"
#include "fog/RetailFogModel.hpp"

#include <cmath>
#include <initializer_list>
#include <limits>

namespace
{
    using check::Check;
    using namespace fogtest;
    using namespace scene::fog;

    bool Finite(const FogSample& s)
    {
        return std::isfinite(s.t) && std::isfinite(s.height) && std::isfinite(s.colour[0]) && std::isfinite(s.colour[1]) &&
               std::isfinite(s.colour[2]);
    }

    /// A row with a straight height curve: FogHeight 0, a height scale of 0.002 (h 1 at 500 yards over the plane).
    WXL_LightState Plane(float density, float heightDensity)
    {
        WXL_LightState s{};
        s.valid = 1;
        s.paramsId = 1;
        s.fogDensity = density;
        s.fogHeightDensity = heightDensity;
        s.fogHeightScaler = 0.002f;
        s.skyFog = Rgb(0x304050);
        return s;
    }

    /// No density: the whole surface is left at every distance and height, and the far clip is the opaque distance.
    void NoDensity()
    {
        const FogRecord r = RecordOf(Plane(0.0f, 0.0f), Camera(250.0f));
        const float points[4][3] = {{300, 0, 0}, {0, 900, -400}, {0, 0, 800}, {5000, 5000, 100}};
        bool all = true;
        for (const auto& p : points)
            all = all && Evaluate(r, p).t == 1.0f;
        Check(all, "no density: T = 1 under, at and over the height plane");
        Check(Near(Evaluate(r, points[0]).height, 0.5f, 1.0e-4f), "no density: the height factor is still made (0.5 here)");
        Check(OpaqueDistance(r, 0.05f, 1000.0f) == 1000.0f && OpaqueDistance(r, 0.05f, 37.5f) == 37.5f,
              "no density: the opaque distance is the far clip");

        WXL_LightState zero{};
        zero.valid = 1;
        const FogRecord z = RecordOf(zero, Camera(100.0f));
        const float far[3] = {0, -20000, 3000};
        Check(Evaluate(z, far).t == 1.0f && Evaluate(z, points[1]).t == 1.0f, "a state all 0: T = 1 everywhere");
    }

    /// The camera inside the fog: nothing special, T(0) < 1 only when MainFogStartDist + FogStartOffset is negative.
    void CameraInFog()
    {
        const float origin[3] = {0, 0, 0};

        WXL_LightState after = Plane(5.0f, 1.0f);
        after.mainFogStartDist = -30.0f;
        after.fogStartOffset = 50.0f;
        Check(Evaluate(RecordOf(after, Camera(0.0f)), origin).t == 1.0f, "a start of -30 and an offset of 50: T(0) = 1");

        WXL_LightState before = Plane(5.0f, 1.0f);
        before.mainFogStartDist = -100.0f;
        before.fogStartOffset = -20.0f;
        const FogRecord ground = RecordOf(before, Camera(0.0f));
        const FogSample g = Evaluate(ground, origin);
        Check(g.height == 0.0f && Near(g.t, std::exp(-0.005f * 120.0f)),
              "a start of -120 at the plane: T(0) = exp(-0.005 x 120)");

        // 250 yards over the plane: h = 0.5, T(0) = lerp(exp(-0.005 x 120), exp(-0.001 x 120), 0.5).
        const FogSample h = Evaluate(RecordOf(before, Camera(250.0f)), origin);
        const float want = 0.5f * (std::exp(-0.6f) + std::exp(-0.12f));
        Check(Near(h.height, 0.5f, 1.0e-5f) && Near(h.t, want, 1.0e-5f) && h.t < 1.0f,
              "a start of -120 at 250 over the plane: T(0) = lerp(Tm, Th, 0.5)");

        // The opaque distance comes 120 yards nearer, and is the first float where less than 5% is left.
        const float opaque = OpaqueDistance(ground, 0.05f, 2000.0f);
        const float at[3] = {opaque, 0, 0};
        const float under[3] = {std::nextafter(opaque, 0.0f), 0, 0};
        Check(Near(opaque, std::log(20.0f) / 0.005f - 120.0f, 1.0e-3f), "a start of -120: the opaque distance 120 yards nearer");
        Check(Evaluate(ground, at).t < 0.05f && !(Evaluate(ground, under).t < 0.05f),
              "OpaqueDistance: under 5% left at the distance, not yet at the float before it");
    }

    /// A point at the camera: no direction, so no sun fog; the colour has moved by sat(-FogStartOffset / EndFogColorDistance).
    void ZeroLength()
    {
        WXL_LightState s = Row6412();
        s.fogStartOffset = -100.0f;
        s.endFogColorDistance = 400.0f;
        s.sunFogColor = {1.0f, 0.0f, 0.0f};
        s.sunFogAngle = 0.5f;
        FogScene scene = Camera(0.0f);
        scene.sunDir[0] = 1.0f, scene.sunDir[1] = 0.0f, scene.sunDir[2] = 0.0f;
        RecordNotes notes;
        const FogRecord r = RecordOf(s, scene, &notes);
        const float origin[3] = {0, 0, 0};
        const FogSample at = Evaluate(r, origin);
        // At the plane h = 0: the main colours alone, from SkyFog toward EndFogColor by 0.25^3.
        const float g = 0.25f * 0.25f * 0.25f;
        const float want[3] = {(0x18 + g * (0x13 - 0x18)) / 255.0f, (0x30 + g * (0x1D - 0x30)) / 255.0f,
                               (0x69 + g * (0x35 - 0x69)) / 255.0f};
        Check(notes.sunGiven && Finite(at) && at.height == 0.0f, "L = 0: every value a number, h 0 at the plane");
        Check(Near(at.colour[0], want[0], 1.0e-5f) && Near(at.colour[1], want[1], 1.0e-5f) &&
                  Near(at.colour[2], want[2], 1.0e-5f),
              "L = 0: no sun fog, the colour moved by sat(100 / 400) cubed");
        Check(ViewRamp(r, 0.0f) == 1.0f, "L = 0: no view ramp, its share 1");
    }

    /// The sun fog off (a black SunFogColor, or SunFogAngle 0.999 and over): f[5].x = f[7].x = 0, the colour untouched.
    void SunOff()
    {
        FogScene scene = Camera(100.0f);
        scene.sunDir[0] = 1.0f, scene.sunDir[1] = 0.0f, scene.sunDir[2] = 0.0f;
        const float toward[3] = {300, 0, 0};
        const FogSample plain = Evaluate(RecordOf(Row6412(), scene), toward);

        WXL_LightState black = Row6412();
        black.sunFogAngle = 0.5f;
        black.sunFogStrength = 1.0f;
        RecordNotes blackNotes;
        const FogRecord b = RecordOf(black, scene, &blackNotes);
        const FogSample bs = Evaluate(b, toward);
        Check(!blackNotes.sunGiven && b.f[5][0] == 0.0f && b.f[7][0] == 0.0f && Finite(bs) && bs.colour[0] == plain.colour[0] &&
                  bs.colour[1] == plain.colour[1] && bs.colour[2] == plain.colour[2],
              "a black SunFogColor: no sun fog toward the sun");

        bool off = true;
        for (const float angle : {0.999f, 1.0f, 2.0f})
        {
            WXL_LightState wide = Row6412();
            wide.sunFogColor = {1.0f, 0.0f, 0.0f};
            wide.sunFogAngle = angle;
            RecordNotes notes;
            const FogRecord w = RecordOf(wide, scene, &notes);
            const FogSample ws = Evaluate(w, toward);
            off = off && !notes.sunGiven && w.f[5][0] == 0.0f && w.f[7][0] == 0.0f && w.f[5][1] == 1.0f && Finite(ws) &&
                  ws.colour[0] == plain.colour[0] && ws.colour[1] == plain.colour[1] && ws.colour[2] == plain.colour[2];
        }
        Check(off, "SunFogAngle 0.999, 1 or 2: no sun fog, no division by 0");

        // Just under the limit the sun fog is on, and the axis of the sun takes its colour whole.
        WXL_LightState narrow = Row6412();
        narrow.sunFogColor = {1.0f, 0.0f, 0.0f};
        narrow.sunFogAngle = 0.998f;
        RecordNotes notes;
        const FogSample n = Evaluate(RecordOf(narrow, scene, &notes), toward);
        Check(notes.sunGiven && Finite(n) && Near(n.colour[0], 1.0f, 1.0e-4f) && Near(n.colour[1], 0.0f, 1.0e-4f),
              "SunFogAngle 0.998: the sun fog on, SunFogColor along the sun");
    }

    /// The far clip in f[12].x is at least 1; a far clip that is not a number makes a record that is not one.
    void FarClip()
    {
        bool held = true;
        for (const float clip : {0.5f, 0.0f, -5.0f, -std::numeric_limits<float>::infinity()})
        {
            FogScene scene = Camera(0.0f);
            scene.farClip = clip;
            held = held && RecordOf(Row6412(), scene).f[12][0] == 1.0f;
        }
        Check(held, "a far clip of 0.5, 0, -5 or -infinity: f[12].x = 1");
        FogScene two = Camera(0.0f);
        two.farClip = 2.0f;
        Check(RecordOf(Row6412(), two).f[12][0] == 2.0f, "a far clip of 2: f[12].x = 2");

        const FogRecord clear = RecordOf(Plane(0.0f, 0.0f), Camera(0.0f));
        Check(OpaqueDistance(clear, 0.05f, 0.5f) == 0.5f, "a far clip of 0.5 and no fog: the opaque distance is 0.5");
        Check(OpaqueDistance(clear, 0.05f, 0.0f) == 0.0f && OpaqueDistance(clear, 0.05f, -5.0f) == 0.0f &&
                  OpaqueDistance(clear, 0.05f, std::numeric_limits<float>::infinity()) == 0.0f,
              "a far clip of 0, -5 or infinity: no opaque distance");

        FogScene nan = Camera(0.0f);
        nan.farClip = std::numeric_limits<float>::quiet_NaN();
        const FogRecord n = RecordOf(Row6412(), nan);
        Check(std::isnan(n.f[12][0]) && n.f[12][2] == 1.0f && n.f[12][3] == 1.0f,
              "a far clip that is not a number: f[12].x is not one");
        const FogResult fog = MakeFog(Row6412(), nan);
        Check(!fog.finite && fog.opaqueDistance == 0.0f && !fog.rampValid,
              "a far clip that is not a number: MakeFog makes nothing");
        Check(OpaqueDistance(RecordOf(Row6412(), Camera(0.0f)), 0.05f, nan.farClip) == 0.0f,
              "OpaqueDistance: a far clip that is not a number gives 0");

        // An input that is not a number reaches the record: MakeFog refuses it.
        for (float WXL_LightState::*input : {&WXL_LightState::fogEnd, &WXL_LightState::endFogColorDistance, &WXL_LightState::sunFogAngle})
        {
            WXL_LightState bad = Row6412();
            bad.sunFogColor = Rgb(0xFFFFFF);   // a sun to read the angle of
            bad.*input = std::numeric_limits<float>::quiet_NaN();
            const FogResult refused = MakeFog(bad, Camera(0.0f));
            Check(!refused.finite && refused.opaqueDistance == 0.0f, "an end, end colour distance or sun angle that is not a number: MakeFog makes nothing");
        }
    }
}

int main()
{
    NoDensity();
    CameraInFog();
    ZeroLength();
    SunOff();
    FarClip();
    return check::Finish();
}
