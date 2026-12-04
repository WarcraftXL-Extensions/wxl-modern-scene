// SPDX-License-Identifier: GPL-3.0-or-later
// Native Vulkan volumetric screen-space sun shafts (godrays) pass for wxl.gxnative v4.
// Consumes NativeFrame::sunDir (skybox-aware), NativeFrame::sunColor, and the 8-bit semantic stencil buffer
// (NativeFrame::slots.y) for exact sky occlusion without depth-epsilon bleeding and zero indoor leakage.

#pragma once

#include <wxl/abi/GxNative.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace wxl { class GxNative; }

namespace scene::post::sun
{
    inline constexpr const char* kProgram = "wxl-modern-scene/sun_shafts";
    inline constexpr float kDefaultStrength = 0.55f;
    inline constexpr float kDefaultDensity = 1.00f;
    inline constexpr float kDefaultDecay = 0.94f;
    inline constexpr float kDefaultExposure = 0.68f;

    struct Params
    {
        float rows[1][4] = {};
        uint32_t Bytes() const { return sizeof(rows); }
    };

    /// Pure parameter builder (tested without the client).
    inline Params BuildParams(float strength)
    {
        Params p{};
        const float clamped = std::isfinite(strength) ? std::clamp(strength, 0.0f, 2.0f) : 0.0f;
        p.rows[0][0] = clamped;
        p.rows[0][1] = kDefaultDensity;
        p.rows[0][2] = kDefaultDecay;
        p.rows[0][3] = kDefaultExposure;
        return p;
    }

    /// Pure pass flags for wxl.gxnative v4 (returns 0 when apiVersion < 4).
    inline uint32_t PassFlags(uint32_t apiVersion)
    {
        if (apiVersion < 4u)
            return 0u;
        return WXL_GX_NATIVE_READS_SCENE | WXL_GX_NATIVE_READS_LINEAR_DEPTH | WXL_GX_NATIVE_READS_STENCIL;
    }

    /// Live settings update (RetailSunShafts, RetailSunShaftsStrength).
    void Configure(bool on, float strength);
    bool Enabled();

    /// Submits the native sun shafts pass at OnWorldRenderEnd (after world fog/water/FFX, before UI/color grading).
    void Render();
}
