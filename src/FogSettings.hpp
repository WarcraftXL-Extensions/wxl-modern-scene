// SPDX-License-Identifier: GPL-3.0-or-later
// What the fog state does (src/fog): the distance the world is drawn to, the view's end fog the other extensions follow,
// and how the retail light row becomes the fog record. Every setting takes effect at the next world frame.

#pragma once

#include <wxl/Annotate.hpp>

struct WXL_SETTINGS("Fog") FogSettings
{
    /// On retail maps, the client's far clip (World::s_farClip, the farclip variable's) brought down to this many yards:
    /// the camera's far plane, so what lies past it is neither culled in nor drawn, and the far chunks are not loaded.
    /// Never above the client's own; neither the variable nor the saved configuration is written. 0: the client's own.
    WXL_SETTING(range(0, 1583), step = 25) float RetailViewDistance = 1000.0f;
    /// The view's end fog: the scene fades into the fog's colour from RetailViewFogStart of the far clip to the far clip.
    /// Published for the draws that follow the fog (wxl.scene.fog). Off: no ramp, and the fog starts at the far clip.
    WXL_SETTING() bool RetailViewFog = true;
    /// Where the view's end fog starts, as a share of the far clip.
    WXL_SETTING(range(0.05, 0.95), step = 0.05) float RetailViewFogStart = 0.7f;
    /// Where wxl.light has no state at the camera (outside every Light of a map without a global one), the fog keeps the
    /// last state the map had at the camera instead of none at all (the world then unfogged). Off: no retail fog there.
    WXL_SETTING() bool RetailFogHoldLight = true;
    /// A light row whose FogHeightCoefficients are all 0 (the older rows of the retail table) shapes the height fog by a
    /// line: the main density (FogDensity) under FogHeight, the height density (FogHeightDensity) reached 1 / FogHeightScaler
    /// yards over it. Off: the four zeros taken as they are, the height density at every height.
    WXL_SETTING() bool RetailFogLinearHeightCurve = true;
    /// The fog styles of fog_styles.json beside the DLL: by map, zone, area or place, the light
    /// row's fog moved (densities, heights, colours), read again when the file changes. No file: the retail fog. Off: the
    /// retail fog whatever the file says.
    WXL_SETTING() bool RetailFogStyles = true;
};
