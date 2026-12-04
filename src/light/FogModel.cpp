// SPDX-License-Identifier: GPL-3.0-or-later
// The retail fog in the 3.3.5 client's fog terms: see FogModel.hpp for the two sides.

#include "light/FogModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace scene::light
{
    namespace
    {
        // CalcFogRate's constants (client addresses 0x00A41B1C, 0x00A40538, 0x00A41B18, 0x009EDC60).
        constexpr float kRateFarClipCap = 700.0f;
        constexpr float kRateRangeBase = 200.0f;
        constexpr float kRateMin = 1.5f;
        constexpr float kRateSpan = 7.0f - 1.5f;
        // CalcColors takes the rate path at or above this band end, in yards (client address 0x00A41B20).
        constexpr float kRatePathMinEnd = 27.777779f;
        // The end ramp's slope: 1 / (1 - 0.3), the constant the retail pixel shaders multiply the ramp by.
        constexpr float kEndRampSlope = 1.428571f;
        // GUESS: the unit of FogDensity. The shader takes the exponent per yard from the register with no scale of its own,
        // so the CPU hands it density x some unit; no source gives the unit. 0.001 reads "1000 / FogDensity yards" as the
        // distance of one e-fold. To change when the CPU side is known.
        constexpr float kDensityUnit = 0.001f;
        // The fit's samples: this many distances from the camera to the far clip, equally spaced. GUESS: equal weights
        // (no source says which distances the eye reads most).
        constexpr int kSamples = 64;
        // The largest start fraction the fit may choose (CalcColors holds a negative one at 0).
        constexpr float kStartMulMax = 0.9f;

        float Sat(float v) { return std::clamp(v, 0.0f, 1.0f); }

        /// The client's ramp, as its terrain vertex program draws it: the share of the scene left.
        float ClientRamp(float d, float start, float end, float rate)
        {
            if (end <= start) return d < end ? 1.0f : 0.0f;
            return std::min(std::pow(std::max((end - d) / (end - start), 0.0f), rate), 1.0f);
        }

        struct Fit
        {
            float mul, rate, error;
        };

        /// Least squares over the samples of the retail curve, by a coarse grid and one finer pass.
        template <class Curve>
        Fit FitRamp(const Curve& retail, float farClip)
        {
            float target[kSamples], dist[kSamples];
            for (int i = 0; i < kSamples; ++i)
            {
                dist[i] = farClip * (static_cast<float>(i) + 0.5f) / kSamples;
                target[i] = retail(dist[i]);
            }
            auto error = [&](float mul, float rate) {
                const float start = farClip * mul;
                float sum = 0.0f;
                for (int i = 0; i < kSamples; ++i)
                {
                    const float gap = ClientRamp(dist[i], start, farClip, rate) - target[i];
                    sum += gap * gap;
                }
                return std::sqrt(sum / kSamples);
            };
            Fit best{0.0f, kRateMin, 1e9f};
            for (float mul = 0.0f; mul <= kStartMulMax + 1e-4f; mul += 0.05f)
                for (float rate = kRateMin; rate <= kRateMin + kRateSpan + 1e-4f; rate += 0.25f)
                {
                    const float e = error(mul, rate);
                    if (e < best.error) best = {mul, rate, e};
                }
            const Fit coarse = best;
            for (float mul = coarse.mul - 0.04f; mul <= coarse.mul + 0.04f + 1e-4f; mul += 0.01f)
                for (float rate = coarse.rate - 0.2f; rate <= coarse.rate + 0.2f + 1e-4f; rate += 0.05f)
                {
                    if (mul < 0.0f || mul > kStartMulMax || rate < kRateMin || rate > kRateMin + kRateSpan) continue;
                    const float e = error(mul, rate);
                    if (e < best.error) best = {mul, rate, e};
                }
            return best;
        }

        /// The cache: the fit depends on a handful of floats, and the detour asks several times a frame.
        struct CacheEntry
        {
            bool used = false;
            std::array<float, 8> key{};
            FogBands bands;
        };
        std::array<CacheEntry, 16> g_cache;
        size_t g_next = 0;

        std::array<float, 8> KeyOf(const WXL_LightState& s, const ClientFog& c)
        {
            return {s.fogDensity, s.fogEnd, s.mainFogStartDist, s.fogStartOffset, c.farClip, static_cast<float>(c.mode), 0.0f, 0.0f};
        }
    }

    float ClientFogRate(float startMul, float end, float farClip)
    {
        const float range = std::min(farClip, kRateFarClipCap) - kRateRangeBase;
        const float distance = end - startMul * end;
        if (distance <= range)
            return (1.0f - distance / range) * kRateSpan + kRateMin;
        return kRateMin;
    }

    float RetailTransmittance(const WXL_LightState& s, float d)
    {
        // Start of the fog: the sum of two registers, read as MainFogStartDist + FogStartOffset (both 0 on many sets).
        const float start = s.mainFogStartDist + s.fogStartOffset;
        // Main exponential: exp(-s * density), the density read as FogDensity; the unit is a GUESS (kDensityUnit).
        // The height exponential (FogHeightDensity) and the height-plane mix ht are left out: ht = 0, the fog of a view
        // along the ground.
        float t = std::exp(-std::max(d - start, 0.0f) * s.fogDensity * kDensityUnit);
        // End ramp: min(T, sat((1 - d / end) * 1.428571)), the end read as FogEnd. GUESS: a row with FogEnd 0
        // has no ramp (the shader would divide by zero and fog everything; the CPU must give it something else).
        if (s.fogEnd > 0.0f)
            t = std::min(t, Sat((1.0f - d / s.fogEnd) * kEndRampSlope));
        return t;
    }

    FogBands CalibratedFog(const WXL_LightState& s, const ClientFog& client)
    {
        const auto key = KeyOf(s, client);
        for (const CacheEntry& e : g_cache)
            if (e.used && e.key == key) return e.bands;

        FogBands out;
        out.guessed = true;  // the density unit and the fit are guesses
        const auto retail = [&](float d) { return RetailTransmittance(s, d); };
        const Fit fit = FitRamp(retail, client.farClip);
        out.startMul = fit.mul;
        out.error = fit.error;
        if (client.mode == 1)
        {
            // CalcColors makes the rate from the band end, so the band end is the one that gives the fitted rate: invert
            // CalcFogRate: distance = range * (1 - (rate - 1.5) / 5.5); end = distance / (1 - mul).
            const float range = std::min(client.farClip, kRateFarClipCap) - kRateRangeBase;
            const float distance = range * (1.0f - (fit.rate - kRateMin) / kRateSpan);
            out.end = std::max(distance / (1.0f - fit.mul), kRatePathMinEnd + 0.01f);
            out.rate = ClientFogRate(fit.mul, out.end, client.farClip);
        }
        else
        {
            // Mode 0 has no rate (fog rate 1, a linear ramp from end * mul to end): GUESS, the end is where the retail
            // curve is down to 5% (the far clip when it never is).
            float end = client.farClip;
            for (int i = 1; i <= 256; ++i)
            {
                const float d = client.farClip * static_cast<float>(i) / 256.0f;
                if (retail(d) < 0.05f)
                {
                    end = d;
                    break;
                }
            }
            out.end = end;
            out.rate = 1.0f;
        }

        CacheEntry& slot = g_cache[g_next++ % g_cache.size()];
        slot.used = true;
        slot.key = key;
        slot.bands = out;
        return out;
    }

    WXL_LightRgb FogColourAt(const WXL_LightState& s, const FogBands&, const ClientFog& client)
    {
        const WXL_LightRgb nearColour = s.skyFog;
        const WXL_LightRgb farColour = s.endFogColor;
        const bool farGiven = farColour.r > 0.0f || farColour.g > 0.0f || farColour.b > 0.0f;
        if (!client.calibrated || !farGiven || s.endFogColorDistance <= 0.0f)
            return nearColour;

        // Retail's colour at distance d: t = sat((d - start offset) / end distance); colour = lerp(near, end, t * t * t)
        // (the cubic is in the shader). The offset is read as FogStartOffset, the end distance as EndFogColorDistance, the
        // colours as SkyFogColor and EndFogColor.
        // The client has one colour: GUESS, the retail colour averaged over the distances to the far clip, each weighted by
        // the fog there (1 - T): what distant objects are fogged to.
        WXL_LightRgb sum{0.0f, 0.0f, 0.0f};
        float weight = 0.0f;
        for (int i = 0; i < kSamples; ++i)
        {
            const float d = client.farClip * (static_cast<float>(i) + 0.5f) / kSamples;
            const float t = Sat((d - s.fogStartOffset) / s.endFogColorDistance);
            const float k = t * t * t;
            const float w = 1.0f - RetailTransmittance(s, d);
            sum.r += w * (nearColour.r + (farColour.r - nearColour.r) * k);
            sum.g += w * (nearColour.g + (farColour.g - nearColour.g) * k);
            sum.b += w * (nearColour.b + (farColour.b - nearColour.b) * k);
            weight += w;
        }
        if (weight <= 1e-6f) return nearColour;
        return {sum.r / weight, sum.g / weight, sum.b / weight};
    }
}
