// SPDX-License-Identifier: GPL-3.0-or-later
// The view's end rules (see ViewFog.hpp).

#include "fog/ViewFog.hpp"

#include <algorithm>
#include <cmath>

namespace scene::fog
{
    float ViewDistanceOf(float setting)
    {
        if (!std::isfinite(setting) || !(setting > 0.0f))
            return 0.0f;
        return std::clamp(setting, kViewDistanceFloor, kViewDistanceCeiling);
    }

    float WantedFarClip(bool retail, float distance, float clientFarClip)
    {
        return retail && distance > 0.0f ? std::min(distance, clientFarClip) : clientFarClip;
    }

    ViewFogRamp ViewFogOf(float farClip, bool on, float share)
    {
        ViewFogRamp ramp;
        if (!std::isfinite(farClip) || !(farClip > 1.0f))
            return ramp;
        if (!on)
        {
            ramp.start = farClip;
            return ramp;
        }
        ramp.start = farClip * (share > 0.0f && share < 1.0f ? share : kViewFogStartDefault);
        ramp.end = farClip;
        return ramp;
    }
}
