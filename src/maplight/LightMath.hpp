// SPDX-License-Identifier: GPL-3.0-or-later
// The maths of a map light: the client's point light terms from a light's start and end, its colour, which lights are made,
// the flicker of an animation, the day's scale, a spot light's cone, and the rows a vertex program reads. No client code:
// linked by the DLL and the tests.

#pragma once

#include "maplight/LightFile.hpp"

#include <wxl/abi/MapLight.h>

#include <cstdint>

namespace scene::maplight
{
    /// The client's point light terms (a point light's constant, linear and quadratic): its programs light a vertex by
    /// colour * max(N.L, 0) / (c + l d + q d^2), with no end: the sum is held to 1 afterwards.
    struct Attenuation
    {
        float constant = 1.0f;
        float linear = 0.0f;
        float quadratic = 0.0f;
    };

    /// What is left of a light at its attenuationEnd. Assumed: the retail falloff curve is not known; 1/16 puts the end
    /// where the light is lost against the sun's and ambient terms.
    inline constexpr float kEndLevel = 1.0f / 16.0f;
    /// The constant term's floor (a light whose start is far into its end would else divide by zero near it): 4 times the
    /// colour at the centre, held to 1 by the programs anyway. Assumed.
    inline constexpr float kMinConstant = 0.25f;

    /// The light's start and end as the client's terms: 1 at attenuationStart, kEndLevel at attenuationEnd (no linear term:
    /// 1 / (c + q d^2) with c + q s^2 = 1 and c + q e^2 = 1 / kEndLevel); when that c falls under kMinConstant (a start past
    /// a quarter of the end) c is kMinConstant and only the end is kept. Assumed (the curve between); a start not under the
    /// end is read as 0, an end not above 0 as 1 yard.
    Attenuation Attenuate(float start, float end);

    /// The light's colour as the client's terms: the file's BGRA bytes / 255 * intensity * scale, as the client makes a
    /// model light's colour (diffuse colour times diffuse intensity). Alpha left out (0 in every file seen).
    Vec3 Colour(const Record& light, float scale);

    /// Why a light is not made.
    enum class Skip : uint8_t
    {
        None,
        Dark,     ///< no colour or no intensity
        Range,    ///< attenuationEnd not above 0
        Position, ///< a position not finite
        Spot,     ///< a spot light, with spots off
        Count,
    };

    Skip Rule(const Record& light, bool spots);

    /// The light's brightness factor at `seconds` for its animation (1 when none or off); `seed` keeps two lights of one
    /// animation apart. Assumed: the amplitude read as a percentage of the intensity taken away at most (5 to 50 in the
    /// files), the frequency as tenths of a hertz (5 to 100: 0.5 to 10 changes a second); sine 1, noise 2, noise step 3.
    float Flicker(const Animation& animation, float seconds, uint32_t seed);

    /// How much of the day it is at the world's day progression (0 midnight, 0.5 noon): 1 from about 7h to 17h, 0 from about
    /// 19h to 5h, a ramp between (the sun's height -cos(2 pi p) from -0.2 to 0.2). Assumed.
    float Daylight(float dayProgression);

    /// The light's intensity and its colour's scale in full day. The owner settled on 1 for both, so Scale is 1 at every
    /// time of day; the day's curve stays in Daylight for a scale that is not 1.
    inline constexpr float kIntensity = 1.0f;
    inline constexpr float kDayScale = 1.0f;

    /// The intensity times the day: what every light's colour is multiplied by.
    float Scale(float dayProgression);

    /// The level the client's programs give a light: 1 / (c + l d + q d^2), no end.
    float Level(const Attenuation& a, float distance);

    /// A light's brightness: the mean of its colour's channels.
    inline float Brightness(const Vec3& colour) { return (colour.x + colour.y + colour.z) * (1.0f / 3.0f); }

    /// A spot light's cone, as the rows carry it: unit direction, cosines of its inner and outer angles.
    struct Cone
    {
        Vec3 direction{};
        float cosInner = 0.0f, cosOuter = 0.0f;
    };

    /// A spot light's cone from its record. Assumed, nothing read states the convention; from the files of two maps: the
    /// light shines along +Z turned by Rz(rotation.z) * Ry(rotation.y) * Rx(rotation.x) (most spots, about 12 yards above the
    /// ground, have rotation (pi, 0, pi): +Z turned half round x points them at the ground); its angles are the cone's whole
    /// openings (outer angles of 2.09 and 2.49 radians occur: as half angles they would light behind the spot), the
    /// cosines of their halves, the inner one kept above the outer.
    Cone SpotCone(const Record& light);

    /// What a cone lets through towards `toPoint` (from the light): smoothstep(cosOuter, cosInner, cos of the angle).
    float ConeFactor(const Cone& cone, const Vec3& toPoint);

    /// One light's four rows: its position less `origin`, 4 / end, its colour, its terms, and the cone (`cone` null for a
    /// point: zero).
    WXL_MapLightRows MakeRows(const Vec3& position, const Vec3& origin, float end, const Vec3& colour, const Attenuation& terms,
                              const Cone* cone);
}
