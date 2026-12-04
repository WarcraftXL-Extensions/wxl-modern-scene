// SPDX-License-Identifier: GPL-3.0-or-later
// The fog of a frame made from a light state: the record, the distance where the scene is all but gone, the density that
// distance stands for and the row of the client's own fog ramp that draws it. The numbers consumers need belong here and
// not in each consumer: the order of the ramp and the bound of its density. No client code: the tests link it.

#pragma once

#include "fog/RetailFogModel.hpp"

#include <wxl/abi/Light.h>

namespace scene::fog
{
    /// The share of the scene left at the opaque distance. GUESS: what share counts as opaque.
    inline constexpr float kOpaqueLeft = 0.05f;

    /// The order n of the client's fog ramp that stands for the retail fog: min(pow(max(1 - k z / n, 0), n), 1) tends to
    /// exp(-k z) as n grows and is within 20% of it at 5 e-folds for 64. GUESS: the order.
    inline constexpr float kRampOrder = 64.0f;

    /// The largest density k, per yard, the ramp is made for: 0.3 is an opaque distance of about 10 yards. A nearer one
    /// would turn every draw the ramp reaches into the fog's colour.
    inline constexpr float kRampMaxDensity = 0.3f;

    /// What a light state and a camera make.
    struct FogResult
    {
        FogRecord record;
        RecordNotes notes;
        bool finite = true;          ///< every register of the record is a number; false: nothing below is made
        float opaqueDistance = 0.0f; ///< yards along the ground where kOpaqueLeft of the scene is left, at most the far clip
        float density = 0.0f;        ///< ln(1 / kOpaqueLeft) / opaqueDistance; 0 without an opaque distance
        bool rampValid = false;      ///< density in (0, kRampMaxDensity]: rampRow and colour are made
        bool rampRefused = false;    ///< an opaque distance came but its density is past kRampMaxDensity (or not a number)
        float rampRow[4] = {};       ///< (-density / kRampOrder, 1, kRampOrder, 0), the client's fog row, when rampValid
        float colour[3] = {};        ///< the fog's colour at the opaque distance along the ground, when rampValid
    };

    /// The fog `state` makes in the camera and view of `env`.
    FogResult MakeFog(const WXL_LightState& state, const FogScene& env);
}
