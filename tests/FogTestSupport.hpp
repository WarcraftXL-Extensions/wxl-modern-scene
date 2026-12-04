// SPDX-License-Identifier: GPL-3.0-or-later
// Made-up light states and small helpers shared by the fog state's tests.

#pragma once

#include "LightTestSupport.hpp"

#include "fog/RetailFogModel.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace fogtest
{
    using lighttest::Rgb;

    /// Within `tolerance` of `b`, relative above 1.
    inline bool Near(float a, float b, float tolerance = 1.0e-5f)
    {
        return std::fabs(a - b) <= tolerance * std::fmax(1.0f, std::fabs(b));
    }

    /// A map's global light at midnight, as a row of the retail light table holds it: FogEnd 0, a main density of 5 (0.005 a
    /// yard), a height density of 1, a height curve of its own, a colour distance of 500 and no sun fog.
    inline WXL_LightState Row6412()
    {
        WXL_LightState s{};
        s.valid = 1;
        s.lightId = 13346;
        s.paramsId = 6412;
        s.fogEnd = 0.0f;
        s.fogScaler = 0.0f;
        s.fogDensity = 5.0f;
        s.fogHeight = 0.0f;
        s.fogHeightScaler = 0.0012f;
        s.fogHeightDensity = 1.0f;
        s.sunFogAngle = 1.0f;
        s.sunFogStrength = 1.0f;
        s.endFogColorDistance = 500.0f;
        const float h[4] = {0.00125f, 0.61455f, 0.20615f, 0.18884f};
        std::memcpy(s.fogHeightCoefficients, h, sizeof h);
        s.skyFog = Rgb(0x183069);
        s.endFogColor = Rgb(0x131D35);
        s.fogHeightColor = Rgb(0x12192A);
        s.endFogHeightColor = Rgb(0x0D3C79);
        return s;
    }

    /// A morning row with FogHeightCoefficients all 0 (the older rows of the table): a main density of 2, a height plane at
    /// 500 yards, a height density of 40, a sun fog angle.
    inline WXL_LightState Row3944()
    {
        WXL_LightState s{};
        s.valid = 1;
        s.lightId = 15277;
        s.paramsId = 3944;
        s.fogDensity = 2.0f;
        s.fogHeight = 500.0f;
        s.fogHeightScaler = 0.000625f;
        s.fogHeightDensity = 40.0f;
        s.sunFogAngle = 0.74426f;
        s.sunFogStrength = 1.0f;
        s.endFogColorDistance = 1600.0f;
        return s;
    }

    /// A camera at `z` yards with a far clip of 1000.
    inline scene::fog::FogScene Camera(float z)
    {
        scene::fog::FogScene env;
        env.cameraZ = z;
        env.farClip = 1000.0f;
        return env;
    }
}
