// SPDX-License-Identifier: GPL-3.0-or-later
// The newer client's fog (see RetailFogModel.hpp for the sources). Line numbers are those of the height fog's listing,
// asm/pixel/liquidfog/000.asm.

#include "fog/RetailFogModel.hpp"

#include "light/FogModel.hpp"

#include <algorithm>
#include <cmath>

namespace scene::fog
{
    namespace
    {
        float Sat(float v) { return std::clamp(v, 0.0f, 1.0f); }

        /// poly3(c, x) = c.x x^3 + c.y x^2 + c.z x + c.w (l.107-112: `mul x^2`, `mul x^3`, `mul x^2 * c.y`, `mad c.x x^3`,
        /// `mad c.z x`, `add c.w`).
        float Poly(const float (&c)[4], float x) { return c[0] * x * x * x + c[1] * x * x + c[2] * x + c[3]; }

        void Rgb(float (&row)[4], int first, const WXL_LightRgb& c)
        {
            row[first] = c.r;
            row[first + 1] = c.g;
            row[first + 2] = c.b;
        }

        bool Black(const WXL_LightRgb& c) { return c.r <= 0.0f && c.g <= 0.0f && c.b <= 0.0f; }

        /// A table cubic c0 + c1 x + c2 x^2 + c3 x^3 in the registers' order (x^3 first). GUESS: the column's order. On every
        /// row read, the columns taken so give poly(0) about 0 and poly(1) about 1 ([0.00125, 0.61455, 0.20615, 0.18884]:
        /// 0.00125 and 1.0108; [-0.00448, 1.08429, -3.47751, 3.38515]: -0.0045 and 0.987), a shaping of 0..1; taken the other
        /// way they give 0.189 and 3.385 at 0.
        void Cubic(float (&row)[4], const float (&c)[4])
        {
            row[0] = c[3];
            row[1] = c[2];
            row[2] = c[1];
            row[3] = c[0];
        }
    }

    FogRecord RecordOf(const WXL_LightState& s, const FogScene& env, RecordNotes* notes)
    {
        FogRecord m;
        float(&f)[14][4] = m.f;
        RecordNotes n;

        // f[0] = (start, end, main density, start offset): l.96-98 s = max(d - f[0].w - f[0].x, 0), l.115-118 exp(-s f[0].z),
        // l.114 and l.121-123 the end ramp 0 at d = f[0].y. GUESS: MainFogStartDist, FogEnd, FogDensity,
        // FogStartOffset. A FogEnd of 0 (every row read) would make the ramp 0 everywhere (d / 0): GUESS, no ramp.
        n.endGiven = s.fogEnd > 0.0f;
        f[0][0] = s.mainFogStartDist;
        f[0][1] = n.endGiven ? s.fogEnd : kNoDistance;
        f[0][2] = s.fogDensity * light::kDensityUnit;
        f[0][3] = s.fogStartOffset;

        // f[1].x: 0 takes the exponential and height fog (l.85-86), else the older ramp (l.169-176, f[1].yzw: end, scale,
        // exponent). GUESS: the newer fog for every row (the older one has no column left for it).
        f[1][0] = 0.0f;
        f[1][1] = kNoDistance;
        f[1][2] = 1.0f;
        f[1][3] = 1.0f;

        // f[2], f[3].w: the height plane, ht = 1 - sat((dot(f[2].xyz, rel) + f[2].w) f[3].w) (l.103-106). Read as the plane
        // z = FogHeight (up through the camera's height: dot(up, rel) + camZ - FogHeight is the height above it) scaled by
        // FogHeightScaler. GUESS: FogHeight and FogHeightScaler.
        f[2][0] = 0.0f;
        f[2][1] = 0.0f;
        f[2][2] = 1.0f;
        f[2][3] = env.cameraZ - s.fogHeight;
        // f[3].xyz: the main record's near colour, lerp(M[3], M[4].yzw, t^3) (l.77, l.183). GUESS: SkyFogColor.
        Rgb(f[3], 0, s.skyFog);
        f[3][3] = s.fogHeightScaler;

        // f[4].x: the height density, exp(-s f[4].x) (l.99-102); f[4].yzw: the far colour (l.77). GUESS: FogHeightDensity,
        // EndFogColor (black: the near colour, GUESS, as light/FogModel.cpp's colour).
        f[4][0] = s.fogHeightDensity * light::kDensityUnit;
        Rgb(f[4], 1, Black(s.endFogColor) ? s.skyFog : s.endFogColor);

        // f[5].x: the sun's angle, sat(sat(dot(V, f[8].xyz)) - f[5].x) / (1 - f[5].x) (l.186-193): a cosine, since it is taken
        // from one. f[5].yzw: the sun fog's colour (l.187). GUESS: SunFogAngle (as a cosine), SunFogColor. A black
        // SunFogColor (every row read) or an angle of 1 (the division by 0) is no sun fog (GUESS).
        n.sunGiven = !Black(s.sunFogColor) && s.sunFogAngle < 0.999f;
        f[5][0] = n.sunGiven ? s.sunFogAngle : 0.0f;
        Rgb(f[5], 1, s.sunFogColor);

        // f[6].xyz: the height fog's near colour, lerp(M[6], M[13], t) (l.76, l.182); f[6].w: the colour's distance,
        // t = sat((len - f[13].w) / f[6].w) (l.178-179). GUESS: FogHeightColor (black: SkyFogColor), EndFogColorDistance
        // (0: the near colours only, GUESS).
        n.endColourGiven = s.endFogColorDistance > 0.0f;
        const WXL_LightRgb heightColour = Black(s.fogHeightColor) ? s.skyFog : s.fogHeightColor;
        Rgb(f[6], 0, heightColour);
        f[6][3] = n.endColourGiven ? s.endFogColorDistance : kNoDistance;

        // f[7].x: the sun fog's weight, lerp(colour, M[5].yzw, f[7].x * sf^3) (l.188, l.196). GUESS: SunFogStrength.
        f[7][0] = n.sunGiven ? s.sunFogStrength : 0.0f;
        // f[7].yz: not read by retail's loop (l.188 reads f[7].x alone): ours, the view's end ramp (start, 1 / its length;
        // 0: none). GUESS: the older client's fog end in spirit, FogEnd being 0 on every row read.
        const bool view = env.viewEnd > env.viewStart && env.viewEnd > 0.0f;
        f[7][1] = view ? std::max(env.viewStart, 0.0f) : 0.0f;
        f[7][2] = view ? 1.0f / (env.viewEnd - std::max(env.viewStart, 0.0f)) : 0.0f;
        f[7][3] = 0.0f;
        // f[1].yzw: read by retail's loop only for the older ramp (f[1].x not 0, never here): ours, the view ramp's colour.
        if (view)
        {
            f[1][1] = env.viewColour[0];
            f[1][2] = env.viewColour[1];
            f[1][3] = env.viewColour[2];
        }

        // f[8].xyz: the direction the sun fog looks for (l.186, against the unit eye ray): towards the sun. f[8].w: the most of
        // the ray's height left out of the distance (l.87-95: rel moved toward the camera's level by up to f[8].w). GUESS:
        // FogZScalar (0 on every row read).
        f[8][0] = env.sunDir[0];
        f[8][1] = env.sunDir[1];
        f[8][2] = env.sunDir[2];
        f[8][3] = s.fogZScalar;

        // f[9]: the height factor's shaping, ht = 1 - sat(poly3(f[9], 1 - ht)) (l.106-113); f[10], f[11]: the end fog's two
        // shapings, main and height (l.128-141, l.144-155). GUESS: FogHeightCoefficients, MainFogCoefficients,
        // HeightDensityFogCoeff (the latter two 0 on every row read), each in Cubic's order.
        Cubic(f[9], s.fogHeightCoefficients);
        // Four zeros: the line, poly3(x) = x (FogScene::linearHeightCurve, GUESS). Literally, ht = 1 - sat(0) = 1 at every
        // height: a row with FogDensity 2, FogHeight 500 and FogHeightDensity 40 (a height density of 0.04 a yard alone)
        // leaves 5% of the scene at 75 yards wherever the camera stands, FogHeight and FogHeightScaler unread.
        const float* hc = s.fogHeightCoefficients;
        n.heightCurveLinear = env.linearHeightCurve && std::fabs(hc[0]) < 1.0e-7f && std::fabs(hc[1]) < 1.0e-7f &&
                              std::fabs(hc[2]) < 1.0e-7f && std::fabs(hc[3]) < 1.0e-7f;
        if (n.heightCurveLinear)
        {
            const float line[4] = {0.0f, 1.0f, 0.0f, 0.0f};   // c0 + c1 x + c2 x^2 + c3 x^3, DB2 order
            Cubic(f[9], line);
        }
        Cubic(f[10], s.mainFogCoefficients);
        Cubic(f[11], s.heightDensityFogCoeff);

        // f[12] = (end fog's far end, its start, how much of the exponential fog stays over the end fog, the record's weight):
        // l.124-127, l.142, l.164-165 T = lerp(Te, T, f[12].z), l.200 the weight. GUESS: the end fog off (f[12].z = 1, the
        // value an unnamed float column of the light table holds on every row read), its ends the far clip and 0 (so nothing
        // divides by 0); weight 1: one record, the blended state wxl.light gives (retail sums up to four, l.62-71, chosen by
        // its CPU).
        f[12][0] = std::max(env.farClip, 1.0f);
        f[12][1] = 0.0f;
        f[12][2] = 1.0f;
        f[12][3] = 1.0f;

        // f[13].xyz: the height fog's far colour (l.76); f[13].w: where the colour's distance starts (l.178). GUESS:
        // EndFogHeightColor (black: FogHeightColor), FogStartOffset.
        Rgb(f[13], 0, Black(s.endFogHeightColor) ? heightColour : s.endFogHeightColor);
        f[13][3] = s.fogStartOffset;

        if (notes)
            *notes = n;
        return m;
    }

    float ViewRamp(const FogRecord& m, float len)
    {
        if (!(m.f[7][2] > 0.0f))
            return 1.0f;
        const float x = Sat((len - m.f[7][1]) * m.f[7][2]);
        return 1.0f - x * x * (3.0f - 2.0f * x);
    }

    FogSample Evaluate(const FogRecord& m, const float (&rel)[3])
    {
        const auto& f = m.f;
        FogSample out;
        // l.65-66, l.72-75: len, the unit ray, its height above the camera (up = cb5[173], world z).
        const float len = std::sqrt(rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2]);
        const float h = rel[2];
        const float inv = len > 0.0f ? 1.0f / len : 0.0f;
        const float v[3] = {rel[0] * inv, rel[1] * inv, rel[2] * inv};

        float t = 1.0f, ht = 0.0f;
        if (f[1][0] == 0.0f)
        {
            // l.87-95: the ray's height taken toward the camera's level by up to f[8].w, then its length.
            const float cap = std::max(0.0f, f[8][3]);
            const float lift = h > 0.0f ? std::min(h, cap) : std::min(std::max(h, -f[8][3]), 0.0f);
            const float p[3] = {rel[0], rel[1], rel[2] - lift};
            const float d = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            // l.96-102: the distance past the start, the height exponential.
            const float s = std::max(d - f[0][3] - f[0][0], 0.0f);
            const float th = std::exp(-s * f[4][0]);
            // l.103-113: the height factor.
            float x = 1.0f - Sat((f[2][0] * rel[0] + f[2][1] * rel[1] + f[2][2] * rel[2] + f[2][3]) * f[3][3]);
            ht = 1.0f - Sat(Poly(f[9], x));
            // l.114-123: the main exponential, the mix, the end ramp.
            const float tm = std::exp(-s * f[0][2]);
            t = tm + ht * (th - tm);
            t = std::min(t, Sat((1.0f - d / f[0][1]) * light::kEndRampSlope));
            // l.124-167: the end fog.
            const float u = Sat((d - f[12][1]) / (f[12][0] - f[12][1]));
            const float w = Sat(d / f[12][0]);
            const float e10 = 1.0f - Sat(Poly(f[10], u));
            const float e11 = 1.0f - Sat(Poly(f[11], u));
            const float e = e10 + ht * (e11 - e10);
            const float w0 = Sat(f[0][1] / f[12][0]) - 0.3f;
            const float p10 = Sat(Poly(f[10], w0));
            const float p11 = Sat(Poly(f[11], w0));
            const float p0 = p10 + ht * (p11 - p10);
            const float k = Sat((w - w0) * 3.333333f);
            const float far = Sat(1.0f - (p0 + k * (1.0f - p0)));
            const float te = std::min(e + k * (far - e), e);
            t = te + f[12][2] * (t - te);
        }
        else
        {
            // l.169-176: the older ramp.
            t = std::min(std::pow(std::max((f[1][1] - len) * f[1][2], 0.0f), f[1][3]), 1.0f);
            ht = 0.0f;
        }

        // l.178-185: the colour by distance, near to far, main and height, mixed by ht (the main record's colours; one record).
        const float c = Sat((len - f[13][3]) / f[6][3]);
        const float c3 = c * c * c;
        float col[3];
        for (int i = 0; i < 3; ++i)
        {
            const float heightCol = f[6][i] + c * (f[13][i] - f[6][i]);
            const float mainCol = f[3][i] + c3 * (f[4][i + 1] - f[3][i]);
            col[i] = mainCol + ht * (heightCol - mainCol);
        }
        // l.186-197: the sun fog.
        float sd = Sat(Sat(v[0] * f[8][0] + v[1] * f[8][1] + v[2] * f[8][2]) - f[5][0]);
        if (sd > 0.0f)
        {
            sd = sd / (1.0f - f[5][0]);
            sd = sd * sd * sd;
            for (int i = 0; i < 3; ++i)
                col[i] += sd * (f[5][i + 1] - col[i]) * f[7][0];
        }
        // Ours: the view's end ramp over that, into its own colour: lerp(view colour, lerp(colour, surface, t), v).
        const float vr = ViewRamp(m, len);
        out.t = t * vr;
        out.height = ht;
        for (int i = 0; i < 3; ++i)
        {
            const float view = m.f[7][2] > 0.0f ? m.f[1][i + 1] : col[i];
            out.colour[i] = out.t < 1.0f ? (view * (1.0f - vr) + col[i] * (1.0f - t) * vr) / (1.0f - out.t) : col[i];
        }
        return out;
    }

    float OpaqueDistance(const FogRecord& m, float left, float farClip)
    {
        if (!(farClip > 0.0f) || !std::isfinite(farClip))
            return 0.0f;
        // T falls with the distance along a level ray: the first step under `left`, then halving between it and the one before.
        auto t = [&](float d) {
            const float rel[3] = {d, 0.0f, 0.0f};
            return Evaluate(m, rel).t;
        };
        float lo = 0.0f, hi = 0.0f;
        for (float d = 16.0f;; d *= 1.5f)
        {
            const float at = std::min(d, farClip);
            if (t(at) < left)
            {
                hi = at;
                break;
            }
            lo = at;
            if (at >= farClip)
                return farClip;
        }
        for (int i = 0; i < 24; ++i)
        {
            const float mid = 0.5f * (lo + hi);
            (t(mid) < left ? hi : lo) = mid;
        }
        return hi;
    }
}
