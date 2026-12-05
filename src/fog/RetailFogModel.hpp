// SPDX-License-Identifier: GPL-3.0-or-later
// The CPU model of the retail height fog. No client code: the tests link it.
//
// A light state (the fog columns of the light table, already blended) and the scene (camera height, sun, far clip, the
// view's end) make one fog record of 14 rows of 4 floats, of weight 1, the block the GPU programs read. The record then
// tells what it does to a point r seen from the camera, at length L:
//   distance       D = |r| with up to fogZScalar of its height taken out; s = max(D - start offset - start, 0);
//   height factor  h = 1 - sat(Q(1 - sat((point height - FogHeight) FogHeightScaler))), Q the height curve (a cubic);
//                  with the straight curve Q(q) = q, h = sat((point height - FogHeight) FogHeightScaler);
//   share left     T = lerp(exp(-main density s), exp(-height density s), h), at most sat((1 - D / FogEnd) / 0.7);
//   colour         lerp(near, far, g^3) for the main fog and lerp(near, far, g) for the height fog, mixed by h, with
//                  g = sat((L - start offset) / EndFogColorDistance); then pulled toward SunFogColor inside the sun's cone;
//   view ramp      (the extension's own) a smoothstep from the view's start to its end, into the view's colour.
// Only the height of the point counts: there is no integral along the ray. The end fog (rows 10 to 12) is written neutral
// (f[12].z = 1) and not evaluated.

#pragma once

#include <wxl/abi/Light.h>

namespace scene::fog
{
    /// A distance that is none: its ratios are 0.
    inline constexpr float kNoDistance = 1.0e30f;

    /// The fog record: f[k] is row k, its x y z w are f[k][0] to f[k][3]. The layout is a contract: the record is copied
    /// byte for byte into WXL_SceneFogState::record for the GPU programs.
    ///   0  start, end (kNoDistance: none), main density per yard, start offset
    ///   1  mode (0), view colour r g b (kNoDistance 1 1 without a view ramp)
    ///   2  up vector x y z, camera height above the height plane
    ///   3  near main colour r g b, height scale
    ///   4  height density per yard, far main colour r g b
    ///   5  sun cone cosine (0: no sun fog), sun colour r g b
    ///   6  near height colour r g b, colour distance (kNoDistance: none)
    ///   7  sun strength (0: no sun fog), view ramp start, 1 / view ramp length (0: none), 0
    ///   8  direction to the sun x y z, height share left out of the distance
    ///   9  height curve, x^3 first
    ///  10  main end fog curve, x^3 first
    ///  11  height end fog curve, x^3 first
    ///  12  end fog far, end fog near, end fog off share (1: off), weight
    ///  13  far height colour r g b, start offset
    struct FogRecord
    {
        float f[14][4] = {};
    };

    /// What the record is made from besides the light state.
    struct FogScene
    {
        float cameraZ = 0.0f;                   ///< camera height, yards
        float sunDir[3] = {0.0f, 0.0f, 1.0f};   ///< unit vector toward the sun
        float farClip = 1000.0f;                ///< yards
        float viewStart = 0.0f;                 ///< the view ramp's start, yards
        float viewEnd = 0.0f;                   ///< the view ramp's end, yards; not past viewStart or 0: no view ramp
        float viewColour[3] = {};               ///< the colour the view ramp fades into
        bool linearHeightCurve = true;          ///< FogHeightCoefficients all 0 read as the straight curve
    };

    /// What RecordOf found in the light state.
    struct RecordNotes
    {
        bool endGiven = false;          ///< FogEnd > 0: the end ramp is on
        bool endColourGiven = false;    ///< EndFogColorDistance > 0: the colours move toward the far ones
        bool sunGiven = false;          ///< a sun colour that is not black and a cone narrower than 0.999
        bool heightCurveLinear = false; ///< the height curve was read as the straight one
    };

    /// The record of `state` in `scene`; `notes`, when given, says what was found.
    FogRecord RecordOf(const WXL_LightState& state, const FogScene& scene, RecordNotes* notes = nullptr);

    /// What a record does to one point.
    struct FogSample
    {
        float t = 1.0f;          ///< share of the surface left
        float colour[3] = {};    ///< fog colour C: the pixel is C (1 - t) + surface t
        float height = 0.0f;     ///< height factor, 0 at and under the height plane
    };

    /// The view ramp's share left at `len` yards: 1 without a view ramp, 1 before its start, 0 from its end.
    float ViewRamp(const FogRecord& record, float len);

    /// The fog at the point `rel` (point minus camera, world axes, z up).
    FogSample Evaluate(const FogRecord& record, const float (&rel)[3]);

    /// The first distance along the ground at the camera's height where less than `left` of the scene is left, at float
    /// precision and taken on the far side; `farClip` when the scene keeps `left` up to it; 0 when `farClip` is not a
    /// positive number.
    float OpaqueDistance(const FogRecord& record, float left, float farClip);
}
