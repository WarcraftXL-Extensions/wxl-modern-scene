// SPDX-License-Identifier: GPL-3.0-or-later
// The client's DayNight::CurrentLight: the colours and values one light set gives at a time of day. wxl/offsets does not
// carry its layout, so it is declared here with the client's offsets checked at compile time.

#pragma once

#include <wxl/offsets/CImVector.hpp>

#include <cstddef>
#include <cstdint>

namespace scene::light
{
    using Color = wxl::offsets::layout::CImVector;

    struct SkyboxBlend
    {
        uint32_t m_id;
        float m_weight;
    };

    /// The members keep the client's names.
    struct CurrentLight
    {
        Color m_ambient;           // 0x00
        Color m_diffuse;           // 0x04
        Color m_shadowOpacity;     // 0x08, the red channel is the opacity
        Color m_skyColors[6];      // 0x0C, the sixth is the fog colour
        Color m_sunCloudColors[5]; // 0x24
        Color m_waterColors[4];    // 0x38
        float m_fogEnd;            // 0x48
        float m_fogStartMul;       // 0x4C
        float m_fogRate;           // 0x50
        float m_highlightSky;      // 0x54
        float m_glow;              // 0x58
        float m_floatBand2;        // 0x5C
        float m_cloudDensity;      // 0x60
        float m_floatBand4;        // 0x64
        float m_floatBand5;        // 0x68
        float m_waterShallowAlpha; // 0x6C
        float m_waterDeepAlpha;    // 0x70
        float m_oceanShallowAlpha; // 0x74
        float m_oceanDeepAlpha;    // 0x78
        SkyboxBlend m_skyboxes[3]; // 0x7C
        uint32_t m_cloudTypeId;    // 0x94
        float m_cloudWeight;       // 0x98
    };

    static_assert(sizeof(CurrentLight) == 0x9C);
    static_assert(offsetof(CurrentLight, m_diffuse) == 0x04 && offsetof(CurrentLight, m_shadowOpacity) == 0x08);
    static_assert(offsetof(CurrentLight, m_skyColors) == 0x0C && offsetof(CurrentLight, m_sunCloudColors) == 0x24);
    static_assert(offsetof(CurrentLight, m_waterColors) == 0x38 && offsetof(CurrentLight, m_fogEnd) == 0x48);
    static_assert(offsetof(CurrentLight, m_fogRate) == 0x50 && offsetof(CurrentLight, m_highlightSky) == 0x54);
    static_assert(offsetof(CurrentLight, m_floatBand2) == 0x5C && offsetof(CurrentLight, m_floatBand5) == 0x68);
    static_assert(offsetof(CurrentLight, m_waterShallowAlpha) == 0x6C && offsetof(CurrentLight, m_skyboxes) == 0x7C);
    static_assert(offsetof(CurrentLight, m_cloudTypeId) == 0x94 && offsetof(CurrentLight, m_cloudWeight) == 0x98);
}
