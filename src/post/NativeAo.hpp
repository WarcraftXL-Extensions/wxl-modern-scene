// SPDX-License-Identifier: GPL-3.0-or-later
// Native Vulkan Ground-Truth Horizon-Based Ambient Occlusion (GTAO) passes for wxl.gxnative v3.

#pragma once

#include <cstdint>

namespace wxl { class GxNative; }

namespace scene::post::ao
{
    inline constexpr const char* kProgramPrefilter = "wxl-modern-scene/ao_prefilter";
    inline constexpr const char* kProgramGtao      = "wxl-modern-scene/ao_gtao";
    inline constexpr const char* kProgramApply     = "wxl-modern-scene/ao_apply";

    inline constexpr uint32_t kVolumeDepth = 12u; // ceil(W/2) x ceil(H/2) x 1 RGBA16F: (viewZ, viewNormal.xyz)
    inline constexpr uint32_t kVolumeRaw   = 13u; // ceil(W/2) x ceil(H/2) x 1 RG16F:   (visibility, viewZ)

    void Configure(bool on, float strength, float radiusYards);
    bool Enabled();

    /// Submits the 3 native ambient occlusion passes over the pure opaque world (called at OnLiquidRender pass 1 before height fog and water).
    void Draw(const wxl::GxNative& gx, uint32_t width, uint32_t height, float shadowOpacity);
}
