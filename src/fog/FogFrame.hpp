// SPDX-License-Identifier: GPL-3.0-or-later
// The world's fog state, computed at the start of every world frame and published as wxl.scene.fog. It reads the lighting
// through wxl.light (the state at the camera, styled by the fog styles), the client's day and night state for the sky fog
// and the far clip, and the camera; it draws nothing and depends on nothing being drawn.
//
// The fog is the retail fog (active) when the world is lit by a retail light set (the light feed served one in the last
// second), no scripted fog overrides the client's (DayNight::SetOverrideFog) and the camera is not under a liquid. In a
// map object's fog (a group with fogs) the retail sky fog is still the world's, as retail fogs the outside seen from an inside.

#pragma once

#include "FogSettings.hpp"

#include <wxl/abi/Light.h>
#include <wxl/abi/SceneFog.h>

#include <cstdint>

namespace scene::fog
{
    /// Follows `settings` (they outlive this and are read at each world frame).
    void Start(const FogSettings* settings);

    /// The start of a world frame (OnWorldRender): the state of this frame is made.
    void WorldFrame();

    /// What GetState answers: the state of the last world frame copied into `out` (up to its structSize); out->active.
    uint32_t CopyState(WXL_SceneFogState* out);

    /// The light state the fog was last made from: wxl.light's at the camera, or the one held (RetailFogHoldLight); null
    /// before any. The ambient occlusion reads its shadow opacity.
    const WXL_LightState* CameraLight();
}
