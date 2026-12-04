// SPDX-License-Identifier: GPL-3.0-or-later
// Native Vulkan GTAO submission (see NativeAo.hpp).

#include "post/NativeAo.hpp"

#include <wxl/GxNative.hpp>
#include <wxl/Log.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace scene::post::ao
{
    namespace
    {
        bool g_on = true;
        float g_strength = 0.98f;
        float g_radius = 1.40f;
        bool g_firstTold = false;
        uint32_t g_lastRefusal = WXL_GX_NATIVE_OK;

        uint32_t Ceil8(uint32_t n) { return (n + 7u) / 8u; }

        WXL_GxNativeInput VolumeInput(uint32_t number, uint32_t format, uint32_t w, uint32_t h)
        {
            WXL_GxNativeInput in{};
            in.kind = WXL_GX_NATIVE_INPUT_VOLUME;
            in.sampler = WXL_GX_NATIVE_SAMPLER_STORAGE;
            in.texture = WXL_GX_NATIVE_VOLUME(number, format);
            in.reserved = WXL_GX_NATIVE_VOLUME_SIZE(w, h, 1u);
            return in;
        }
    }

    void Configure(bool on, float strength, float radiusYards)
    {
        const bool changed = (on != g_on);
        g_on = on;
        g_strength = std::clamp(strength, 0.0f, 2.0f);
        g_radius = std::clamp(radiusYards, 0.35f, 3.0f);
        if (changed)
        {
            wxl::Log::Info("ambient occlusion (native GTAO): {} (strength {:.2f}, radius {:.2f} yd)",
                           g_on ? "on" : "off", g_strength, g_radius);
        }
    }

    bool Enabled() { return g_on && g_strength > 0.001f; }

    void Draw(const wxl::GxNative& gx, uint32_t width, uint32_t height, float shadowOpacity)
    {
        if (!Enabled() || !gx.Available() || gx.ApiVersion() < 3)
            return;

        const uint32_t fullW = std::clamp(width, 2u, 4094u);
        const uint32_t fullH = std::clamp(height, 2u, 4094u);
        const uint32_t halfW = (fullW + 1u) >> 1u;
        const uint32_t halfH = (fullH + 1u) >> 1u;

        // Gently honour zone ShadowOpacity when provided (keeping contact shadows balanced across bright and moody zones).
        const float zoneFactor = (shadowOpacity > 0.05f && std::isfinite(shadowOpacity))
                                     ? std::clamp(0.85f + 0.25f * shadowOpacity, 0.85f, 1.10f)
                                     : 1.0f;
        const float effectiveStrength = std::clamp(g_strength * zoneFactor, 0.0f, 2.0f);

        float rows[2][4] = {
            {static_cast<float>(halfW), static_cast<float>(halfH), static_cast<float>(fullW), static_cast<float>(fullH)},
            {g_radius, effectiveStrength, 58.0f, 138.0f},
        };

        // Pass 1: half-res depth prefilter + best-edge view-space normal reconstruction.
        WXL_GxNativeInput preIn[1] = {VolumeInput(kVolumeDepth, WXL_GX_NATIVE_VOLUME_RGBA16F, halfW, halfH)};
        WXL_GxNativePass pre = wxl::GxNative::Make(kProgramPrefilter, rows, sizeof rows);
        pre.flags = WXL_GX_NATIVE_COMPUTE | WXL_GX_NATIVE_READS_DEPTH;
        pre.rect[0] = static_cast<int32_t>(Ceil8(halfW));
        pre.rect[1] = static_cast<int32_t>(Ceil8(halfH));
        pre.rect[2] = 1;
        pre.inputs = preIn;
        pre.inputCount = 1;

        uint32_t res = gx.Pass(pre);
        if (res != WXL_GX_NATIVE_OK)
        {
            if (res != g_lastRefusal)
            {
                g_lastRefusal = res;
                wxl::Log::Warn("ambient occlusion (native): {} refused ({}): {}", kProgramPrefilter, res, gx.LastError());
            }
            return;
        }

        // Pass 2: half-res Ground-Truth Horizon-Based Ambient Occlusion (GTAO).
        WXL_GxNativeInput gtaoIn[2] = {
            VolumeInput(kVolumeDepth, WXL_GX_NATIVE_VOLUME_RGBA16F, halfW, halfH),
            VolumeInput(kVolumeRaw, WXL_GX_NATIVE_VOLUME_RG16F, halfW, halfH),
        };
        WXL_GxNativePass gtao = wxl::GxNative::Make(kProgramGtao, rows, sizeof rows);
        gtao.flags = WXL_GX_NATIVE_COMPUTE;
        gtao.rect[0] = static_cast<int32_t>(Ceil8(halfW));
        gtao.rect[1] = static_cast<int32_t>(Ceil8(halfH));
        gtao.rect[2] = 1;
        gtao.inputs = gtaoIn;
        gtao.inputCount = 2;

        res = gx.Pass(gtao);
        if (res != WXL_GX_NATIVE_OK)
        {
            if (res != g_lastRefusal)
            {
                g_lastRefusal = res;
                wxl::Log::Warn("ambient occlusion (native): {} refused ({}): {}", kProgramGtao, res, gx.LastError());
            }
            return;
        }

        // Pass 3: full-res joint-bilateral depth-aware denoise + multi-bounce composite over opaque scene.
        WXL_GxNativeInput applyIn[1] = {VolumeInput(kVolumeRaw, WXL_GX_NATIVE_VOLUME_RG16F, halfW, halfH)};
        WXL_GxNativePass apply = wxl::GxNative::Make(kProgramApply, rows, sizeof rows);
        apply.flags = WXL_GX_NATIVE_READS_SCENE | WXL_GX_NATIVE_READS_DEPTH;
        apply.inputs = applyIn;
        apply.inputCount = 1;

        res = gx.Pass(apply);
        if (res != WXL_GX_NATIVE_OK)
        {
            if (res != g_lastRefusal)
            {
                g_lastRefusal = res;
                wxl::Log::Warn("ambient occlusion (native): {} refused ({}): {}", kProgramApply, res, gx.LastError());
            }
            return;
        }

        if (!g_firstTold)
        {
            g_firstTold = true;
            wxl::Log::Info("ambient occlusion (native GTAO): active on {}x{} (half {}x{}, strength {:.2f}, radius {:.2f} yd); "
                           "GPU times in renderer log (\"by program: wxl-modern-scene/ao_...\")",
                           fullW, fullH, halfW, halfH, effectiveStrength, g_radius);
        }
    }
}
