// SPDX-License-Identifier: GPL-3.0-or-later
// Made-up lighting states and small helpers shared by the light feed's tests.

#pragma once

#include "light/LightBands.hpp"

#include <cmath>
#include <cstdint>

namespace lighttest
{
    inline WXL_LightRgb Rgb(uint32_t packed)
    {
        return {((packed >> 16) & 0xFF) / 255.0f, ((packed >> 8) & 0xFF) / 255.0f, (packed & 0xFF) / 255.0f};
    }

    inline bool Is(const scene::light::Color& c, uint32_t packed)
    {
        return c.r == ((packed >> 16) & 0xFF) && c.g == ((packed >> 8) & 0xFF) && c.b == (packed & 0xFF) && c.a == 0xFF;
    }

    inline bool Near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

    inline scene::light::LightParamsRec Params(uint32_t id)
    {
        scene::light::LightParamsRec p{};
        p.m_id = static_cast<int32_t>(id);
        return p;
    }

    /// A state as a retail map's sets are: direct, ambient, fog and water given; sky, sun, clouds and shadow at 0.
    inline WXL_LightState SampleState()
    {
        WXL_LightState s{};
        s.valid = 1;
        s.direct = Rgb(0x5e99c6);
        s.ambient = Rgb(0x1a3855);
        s.skyFog = Rgb(0x00536f);
        s.oceanClose = s.riverClose = Rgb(0x1e303e);
        s.oceanFar = s.riverFar = Rgb(0x001317);
        s.fogEnd = 6500.0f;
        s.fogScaler = 0.1f;
        s.glow = 0.25f;
        s.waterShallowAlpha = 0.5f;
        return s;
    }
}
