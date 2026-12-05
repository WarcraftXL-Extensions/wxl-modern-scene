// SPDX-License-Identifier: GPL-3.0-or-later
// The CPU model of the retail height fog (see RetailFogModel.hpp): the record a light state makes, what a record does to a
// point, and the distance along the ground where the fog is all but opaque.

#include "fog/RetailFogModel.hpp"

#include "light/FogModel.hpp"

#include <bit>
#include <cmath>
#include <cstdint>

namespace scene::fog
{
    namespace
    {
        // The rows of the record (see FogRecord).
        constexpr int kRowMain = 0;
        constexpr int kRowView = 1;
        constexpr int kRowPlane = 2;
        constexpr int kRowNear = 3;
        constexpr int kRowFar = 4;
        constexpr int kRowSun = 5;
        constexpr int kRowHeightNear = 6;
        constexpr int kRowStrength = 7;
        constexpr int kRowSunDir = 8;
        constexpr int kRowHeightCurve = 9;
        constexpr int kRowMainEndCurve = 10;
        constexpr int kRowHeightEndCurve = 11;
        constexpr int kRowEndFog = 12;
        constexpr int kRowHeightFar = 13;

        /// A sun cone at least this wide (as a cosine) is no sun fog.
        constexpr float kSunConeLimit = 0.999f;
        /// Height coefficients all under this (in magnitude) are the curve of zeros.
        constexpr float kZeroCoefficient = 1.0e-7f;

        float Sat(float a)
        {
            return a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
        }

        float Mix(float a, float b, float t)
        {
            return a + t * (b - a);
        }

        bool Black(const WXL_LightRgb& c)
        {
            return c.r <= 0.0f && c.g <= 0.0f && c.b <= 0.0f;
        }

        /// A row (x, y, z, w) as the cubic x q^3 + y q^2 + z q + w.
        float Cubic(const float (&row)[4], float q)
        {
            return ((row[0] * q + row[1]) * q + row[2]) * q + row[3];
        }

        /// The table's coefficients (g0, g1, g2, g3) as a row, x^3 first.
        void PutCurve(float (&row)[4], const float (&g)[4])
        {
            row[0] = g[3];
            row[1] = g[2];
            row[2] = g[1];
            row[3] = g[0];
        }

        void PutColour(float* out, const WXL_LightRgb& c)
        {
            out[0] = c.r;
            out[1] = c.g;
            out[2] = c.b;
        }

        /// The shares a record leaves at one point, without the colours.
        struct Shares
        {
            float len = 0.0f;   ///< |r|
            float fog = 1.0f;   ///< share left by the fog alone (before the view ramp)
            float height = 0.0f;
            float view = 1.0f;  ///< share left by the view ramp
        };

        Shares SharesAt(const FogRecord& record, const float (&rel)[3])
        {
            const auto& f = record.f;
            Shares out;
            out.len = std::sqrt(rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2]);
            out.view = ViewRamp(record, out.len);
            if (f[kRowView][0] != 0.0f)
            {
                // The older mode: a ramp raised to a power, no height fog.
                const float ramp = std::fmax((f[kRowView][1] - out.len) * f[kRowView][2], 0.0f);
                out.fog = std::fmin(std::pow(ramp, f[kRowView][3]), 1.0f);
                return out;
            }

            // The height of the ray moved toward 0 by up to `lift`, never past it.
            const float lift = f[kRowSunDir][3] > 0.0f ? f[kRowSunDir][3] : 0.0f;
            const float z = rel[2] > lift ? rel[2] - lift : (rel[2] < -lift ? rel[2] + lift : 0.0f);
            const float distance = std::sqrt(rel[0] * rel[0] + rel[1] * rel[1] + z * z);
            const float inFog = std::fmax(distance - f[kRowMain][3] - f[kRowMain][0], 0.0f);

            const auto& plane = f[kRowPlane];
            const float level = (plane[0] * rel[0] + plane[1] * rel[1] + plane[2] * rel[2] + plane[3]) * f[kRowNear][3];
            out.height = 1.0f - Sat(Cubic(f[kRowHeightCurve], 1.0f - Sat(level)));

            const float mainShare = std::exp(-f[kRowMain][2] * inFog);
            const float heightShare = std::exp(-f[kRowFar][0] * inFog);
            const float base = Mix(mainShare, heightShare, out.height);
            const float endRamp = Sat((1.0f - distance / f[kRowMain][1]) * light::kEndRampSlope);
            // The end fog (rows 10 to 12) is the neutral one RecordOf writes: it leaves the share as it is.
            out.fog = std::fmin(base, endRamp);
            return out;
        }

        /// The share left along the ground at `distance` yards.
        float GroundShare(const FogRecord& record, float distance)
        {
            const float along[3] = {distance, 0.0f, 0.0f};
            const Shares s = SharesAt(record, along);
            return s.fog * s.view;
        }
    }

    FogRecord RecordOf(const WXL_LightState& state, const FogScene& scene, RecordNotes* notes)
    {
        FogRecord record;
        auto& f = record.f;

        // A NaN input counts as given: it reaches the record, which is then not finite and refused by its caller.
        const bool endGiven = !(state.fogEnd <= 0.0f);
        const bool endColourGiven = !(state.endFogColorDistance <= 0.0f);
        const bool sunGiven = !Black(state.sunFogColor) && !(state.sunFogAngle >= kSunConeLimit);
        const bool viewGiven = scene.viewEnd > scene.viewStart && scene.viewEnd > 0.0f;
        bool zeroCurve = true;
        for (const float g : state.fogHeightCoefficients)
            zeroCurve = zeroCurve && std::fabs(g) < kZeroCoefficient;
        const bool linear = scene.linearHeightCurve && zeroCurve;

        // Black colours stand for the nearer ones: the far main colour for the sky's, the near height colour for the sky's,
        // the far height colour for the near height colour.
        const WXL_LightRgb& nearMain = state.skyFog;
        const WXL_LightRgb& farMain = Black(state.endFogColor) ? nearMain : state.endFogColor;
        const WXL_LightRgb& nearHeight = Black(state.fogHeightColor) ? nearMain : state.fogHeightColor;
        const WXL_LightRgb& farHeight = Black(state.endFogHeightColor) ? nearHeight : state.endFogHeightColor;

        f[kRowMain][0] = state.mainFogStartDist;
        f[kRowMain][1] = endGiven ? state.fogEnd : kNoDistance;
        f[kRowMain][2] = state.fogDensity * light::kDensityUnit;
        f[kRowMain][3] = state.fogStartOffset;

        f[kRowView][0] = 0.0f;
        f[kRowView][1] = viewGiven ? scene.viewColour[0] : kNoDistance;
        f[kRowView][2] = viewGiven ? scene.viewColour[1] : 1.0f;
        f[kRowView][3] = viewGiven ? scene.viewColour[2] : 1.0f;

        f[kRowPlane][0] = 0.0f;
        f[kRowPlane][1] = 0.0f;
        f[kRowPlane][2] = 1.0f;
        f[kRowPlane][3] = scene.cameraZ - state.fogHeight;

        PutColour(f[kRowNear], nearMain);
        f[kRowNear][3] = state.fogHeightScaler;

        f[kRowFar][0] = state.fogHeightDensity * light::kDensityUnit;
        PutColour(f[kRowFar] + 1, farMain);

        f[kRowSun][0] = sunGiven ? state.sunFogAngle : 0.0f;
        PutColour(f[kRowSun] + 1, state.sunFogColor);

        PutColour(f[kRowHeightNear], nearHeight);
        f[kRowHeightNear][3] = endColourGiven ? state.endFogColorDistance : kNoDistance;

        f[kRowStrength][0] = sunGiven ? state.sunFogStrength : 0.0f;
        if (viewGiven)
        {
            const float start = scene.viewStart > 0.0f ? scene.viewStart : 0.0f;
            f[kRowStrength][1] = start;
            f[kRowStrength][2] = 1.0f / (scene.viewEnd - start);
        }
        f[kRowStrength][3] = 0.0f;

        for (int i = 0; i < 3; ++i)
            f[kRowSunDir][i] = scene.sunDir[i];
        f[kRowSunDir][3] = state.fogZScalar;

        if (linear)
        {
            f[kRowHeightCurve][0] = 0.0f;
            f[kRowHeightCurve][1] = 0.0f;
            f[kRowHeightCurve][2] = 1.0f;
            f[kRowHeightCurve][3] = 0.0f;
        }
        else
        {
            PutCurve(f[kRowHeightCurve], state.fogHeightCoefficients);
        }
        PutCurve(f[kRowMainEndCurve], state.mainFogCoefficients);
        PutCurve(f[kRowHeightEndCurve], state.heightDensityFogCoeff);

        // The end fog off: far at the far clip (at least 1, a NaN kept), near at 0, its share 1; the weight 1.
        f[kRowEndFog][0] = scene.farClip < 1.0f ? 1.0f : scene.farClip;
        f[kRowEndFog][1] = 0.0f;
        f[kRowEndFog][2] = 1.0f;
        f[kRowEndFog][3] = 1.0f;

        PutColour(f[kRowHeightFar], farHeight);
        f[kRowHeightFar][3] = state.fogStartOffset;

        if (notes)
        {
            notes->endGiven = endGiven;
            notes->endColourGiven = endColourGiven;
            notes->sunGiven = sunGiven;
            notes->heightCurveLinear = linear;
        }
        return record;
    }

    float ViewRamp(const FogRecord& record, float len)
    {
        const float scale = record.f[kRowStrength][2];
        if (!(scale > 0.0f))
            return 1.0f;
        const float a = Sat((len - record.f[kRowStrength][1]) * scale);
        return 1.0f - a * a * (3.0f - 2.0f * a);
    }

    FogSample Evaluate(const FogRecord& record, const float (&rel)[3])
    {
        const auto& f = record.f;
        const Shares s = SharesAt(record, rel);
        FogSample out;
        out.t = s.fog * s.view;
        out.height = s.height;

        // The colour moves with the true length, from the start offset over the colour distance.
        const float g = Sat((s.len - f[kRowHeightFar][3]) / f[kRowHeightNear][3]);
        const float g3 = g * g * g;
        float colour[3];
        for (int i = 0; i < 3; ++i)
        {
            const float mainColour = Mix(f[kRowNear][i], f[kRowFar][i + 1], g3);
            const float heightColour = Mix(f[kRowHeightNear][i], f[kRowHeightFar][i], g);
            colour[i] = Mix(mainColour, heightColour, s.height);
        }

        // The sun fog: inside the cone of cosine f[5].x around the sun, toward the sun's colour by the cube of the depth.
        // At length 0 there is no direction and so no sun fog.
        if (s.len > 0.0f)
        {
            const float u[3] = {rel[0] / s.len, rel[1] / s.len, rel[2] / s.len};
            const float toSun = u[0] * f[kRowSunDir][0] + u[1] * f[kRowSunDir][1] + u[2] * f[kRowSunDir][2];
            const float cone = f[kRowSun][0];
            const float inside = Sat(Sat(toSun) - cone);
            if (inside > 0.0f)
            {
                const float depth = inside / (1.0f - cone);
                const float share = depth * depth * depth * f[kRowStrength][0];
                for (int i = 0; i < 3; ++i)
                    colour[i] = Mix(colour[i], f[kRowSun][i + 1], share);
            }
        }

        // The view ramp: the pixel is lerp(view colour, lerp(colour, surface, fog), view), written as C (1 - t) + surface t.
        // A view share under 1 means a view ramp, so a view colour in f[1].yzw; at a view share of 1, C is the fog's colour.
        if (s.view < 1.0f && out.t < 1.0f)
        {
            const float hidden = 1.0f - out.t;
            for (int i = 0; i < 3; ++i)
                out.colour[i] = (f[kRowView][i + 1] * (1.0f - s.view) + colour[i] * (1.0f - s.fog) * s.view) / hidden;
        }
        else
        {
            for (int i = 0; i < 3; ++i)
                out.colour[i] = colour[i];
        }
        return out;
    }

    float OpaqueDistance(const FogRecord& record, float left, float farClip)
    {
        if (!(farClip > 0.0f) || !std::isfinite(farClip))
            return 0.0f;
        // The share is taken to fall with the distance: when it keeps `left` at the far clip, it keeps it all the way.
        if (!(GroundShare(record, farClip) < left))
            return farClip;
        if (GroundShare(record, 0.0f) < left)
            return 0.0f;
        // Halve the floats between a distance that keeps `left` and one that does not: the bits of positive floats are in
        // the order of their values, so the search ends on two neighbours and gives the far one.
        std::uint32_t keeps = std::bit_cast<std::uint32_t>(0.0f);
        std::uint32_t lost = std::bit_cast<std::uint32_t>(farClip);
        while (lost - keeps > 1)
        {
            const std::uint32_t middle = keeps + (lost - keeps) / 2;
            if (GroundShare(record, std::bit_cast<float>(middle)) < left)
                lost = middle;
            else
                keeps = middle;
        }
        return std::bit_cast<float>(lost);
    }
}
