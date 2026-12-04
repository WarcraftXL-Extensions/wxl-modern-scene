// SPDX-License-Identifier: GPL-3.0-or-later
// The settings of the passes that act on the whole image (src/post): colour grading, ambient occlusion and sun shafts.
// Followed live.

#pragma once

#include <wxl/Annotate.hpp>

struct WXL_SETTINGS("Post") PostSettings
{
    /// A lookup table's FileDataID used instead of the light state's, to look at one (the file named by wxl.fdid, else
    /// fdid\<id>.blp); 0: the light state's.
    WXL_SETTING(range(0, 99999999)) int ColorGradingForce = 0;
    /// Under a renderer that draws the client's GX stream itself (wxl.gxnative v3), screen-space Ground-Truth Horizon-Based
    /// Ambient Occlusion (shaders/ao_*.spv beside the DLL) drawn over the opaque world before height fog and
    /// water for soft contact shadows in crevices, under characters, piers, rocks, and buildings. Direct3D 9 is not touched.
    /// Followed live; lines "ambient occlusion (native)".
    /// Off by default: the native programs (.spv files) are not built in this version.
    WXL_SETTING() bool RetailAmbientOcclusion = false;
    /// Strength of the native ambient occlusion contact shadows (0.0 off, 0.98 balanced default, up to 2.00 bold). Followed live.
    WXL_SETTING(range(0.0, 2.0), step = 0.05) float RetailAoStrength = 0.98f;
    /// World-space sampling radius of the native ambient occlusion in yards (0.40 tight crevices, 1.40 balanced default, up to 3.00 wide). Followed live.
    WXL_SETTING(range(0.4, 3.0), step = 0.05) float RetailAoRadius = 1.40f;
    /// Under a renderer that draws the client's GX stream itself (wxl.gxnative v4), volumetric screen-space sun shafts
    /// (godrays: shaders/sun_shafts.spv beside the DLL) masked by the 8-bit semantic stencil buffer and aligned to the
    /// skybox-aware sun direction. Direct3D 9 is not touched. Followed live; lines "sun shafts (native)".
    /// Off by default: the native programs (.spv files) are not built in this version.
    WXL_SETTING() bool RetailSunShafts = false;
    /// Strength of the native volumetric sun shafts (0.0 off, 0.55 subtle cinematic default, up to 2.00 dramatic). Followed live.
    WXL_SETTING(range(0.0, 2.0), step = 0.05) float RetailSunShaftsStrength = 0.55f;
};
