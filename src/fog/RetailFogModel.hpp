// SPDX-License-Identifier: GPL-3.0-or-later
// The newer client's fog, kept apart from the client and the device so the tests hold it to numbers worked out from the
// disassembly of its pixel programs.
//
// Sources (retail 12.1.7 pixel programs, disassembled):
//   the height fog: the loop over at most four fog records of 14 float4 that every world program runs when the volumetric
//   fog is off. Each step in RetailFogModel.cpp names its lines of the listing (asm/pixel/liquidfog/000.asm).
// What the programs read from a register is certain; which table column the newer client's CPU writes into that register
// is not in the programs: each such link is marked DEVINE (guessed) with what supports it.

#pragma once

#include <wxl/abi/Light.h>

namespace scene::fog
{
    /// One fog record as the programs read it: f[k] = cb5[14 * index + k].
    struct FogRecord
    {
        float f[14][4] = {};
    };

    /// What the record is made from besides the light state.
    struct FogScene
    {
        float cameraZ = 0.0f;                 ///< the camera's world height (yards)
        float sunDir[3] = {0.0f, 0.0f, 1.0f}; ///< towards the sun, world axes, unit
        float farClip = 1000.0f;              ///< the client's far clip (yards)
        /// The view's end ramp (ours, not retail's: the older client's fog end in spirit): the scene fades into the fog's
        /// colour from viewStart to viewEnd yards (along the ray), opaque past it; viewEnd 0: none. DEVINE throughout.
        float viewStart = 0.0f, viewEnd = 0.0f;
        /// The colour the scene fades into there: the client's own fog colour (its sky's horizon, DayNight's sky colour 5),
        /// so what the far clip cuts meets a sky of its colour, as in the older client (DEVINE).
        float viewColour[3] = {};
        /// FogHeightCoefficients all 0 shape the height factor linearly (poly3 = x) instead of literally (poly3 = 0, which
        /// makes the height fog whole at every height, FogHeight and FogHeightScaler then unread). DEVINE: the retail light
        /// table holds most of its rows with the four at 0 (the older rows), many of them with a FogHeightScaler; every
        /// curve a row does give runs from about 0 at 0 to about 1 at 1, one of them the line itself.
        bool linearHeightCurve = true;
    };

    /// A distance standing for "none" (a FogEnd of 0, an EndFogColorDistance of 0): divides to 0 in the programs. The unit
    /// of FogDensity and the end ramp's slope are light/FogModel.hpp's (kDensityUnit, kEndRampSlope).
    inline constexpr float kNoDistance = 1.0e30f;

    /// Why each register holds what it holds, for the log.
    struct RecordNotes
    {
        bool endGiven = false;           ///< FogEnd > 0: the end ramp is on
        bool endColourGiven = false;     ///< EndFogColorDistance > 0: the colour runs toward EndFogColor
        bool sunGiven = false;           ///< SunFogColor not black and SunFogAngle < 1: the sun fog is on
        bool heightCurveLinear = false;  ///< FogHeightCoefficients all 0, read as the line (FogScene::linearHeightCurve)
    };

    /// The record of a light state (the newer client's table columns, through wxl.light), with weight 1. Every register's
    /// column is listed in RetailFogModel.cpp with its source or DEVINE.
    FogRecord RecordOf(const WXL_LightState& state, const FogScene& env, RecordNotes* notes = nullptr);

    /// What one record does to a point: the share of the surface left (T), the fog's colour, the height factor.
    struct FogSample
    {
        float t = 1.0f;
        float colour[3] = {};
        float height = 0.0f;  ///< ht, 0 the main fog, 1 the height fog
    };

    /// The view's end ramp at `len` yards: 1 before f[7].y, 0 from f[7].y + 1 / f[7].z on, a smoothstep between (f[7].z 0: 1).
    float ViewRamp(const FogRecord& record, float len);

    /// The height fog at `rel` (the point minus the camera, world axes, yards), one record, then the view's end ramp (ours).
    FogSample Evaluate(const FogRecord& record, const float (&rel)[3]);

    /// The distance along the ground at the camera's height past which less than `left` of the scene is left (Evaluate's T,
    /// the height factor included), at most `farClip`: where the fog is all but opaque, for the levels of detail to hide
    /// their changes in. DEVINE: what share counts as opaque (the state publishes 5%).
    float OpaqueDistance(const FogRecord& record, float left, float farClip);
}
