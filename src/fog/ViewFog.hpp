// SPDX-License-Identifier: GPL-3.0-or-later
// The view's end: the distance the world is drawn to on retail maps, and where the fog that fades the scene into the sky
// starts. The rules only; the client's far clip is ViewDistance.hpp's. No client code: the tests link it.

#pragma once

namespace scene::fog
{
    /// World::ValidateFarClip's floor and ceiling on the newer maps, in yards: the client refuses a far clip outside them.
    inline constexpr float kViewDistanceFloor = 183.33333f;
    inline constexpr float kViewDistanceCeiling = 1583.3334f;

    /// The share of the far clip the fog starts at when the setting is not one (not between 0 and 1).
    inline constexpr float kViewFogStartDefault = 0.7f;

    /// The RetailViewDistance setting as a distance in yards held to what the client accepts; 0 (the client's own far clip)
    /// and anything not a number stay 0.
    float ViewDistanceOf(float setting);

    /// The far clip to leave in the client: the client's own, or on a retail map `distance` when that is nearer.
    float WantedFarClip(bool retail, float distance, float clientFarClip);

    /// Where the view's end fog starts and ends, in yards.
    struct ViewFogRamp
    {
        float start = 0.0f;
        float end = 0.0f;  ///< 0: no ramp
    };

    /// With the fog on: from `share` of the far clip to the far clip (a share outside (0, 1) is kViewFogStartDefault). Off:
    /// no ramp, the fog starts at the far clip. No far clip (not above 1, or not a number): all 0.
    ViewFogRamp ViewFogOf(float farClip, bool on, float share);
}
