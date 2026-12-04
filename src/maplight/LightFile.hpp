// SPDX-License-Identifier: GPL-3.0-or-later
// The hand-placed lights of a retail map as its light file keeps them (<map>_lgt.wdt: MPL3 and MPL2 point lights, MSLT
// spot lights, MLTA animations). No client code: linked by the DLL and the tests.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace scene::maplight
{
    struct Vec3
    {
        float x, y, z;
    };

    /// One light of the file, point or spot, as the file keeps it (MPL2 0x34 bytes, MPL3 0x38 bytes, MSLT 0x40 bytes).
    /// Position in game coordinates (x north, y west, z up): the file's own tileX and tileY are (32 - y / 533.33,
    /// 32 - x / 533.33) on the maps seen.
    struct Record
    {
        uint32_t id = 0;
        uint8_t b = 0, g = 0, r = 0, a = 0; ///< the colour as a CImVector: BGRA in the file
        Vec3 position{};
        float attenuationStart = 0.0f;
        float attenuationEnd = 0.0f;
        float intensity = 0.0f;
        uint16_t tileX = 0, tileY = 0;
        int16_t animation = -1; ///< index into the animations, -1 none
        bool spot = false;      ///< from MSLT
        Vec3 rotation{};        ///< 0x20, radians (MSLT; MPL2 and MPL3 keep one too, unused)
        float spotRadius = 0.0f, innerAngle = 0.0f, outerAngle = 0.0f; ///< MSLT 0x2C to 0x34, radians for the angles
    };

    /// MLTA: amplitude, frequency, function (0 off, 1 sine, 2 noise, 3 noise step).
    struct Animation
    {
        float amplitude = 0.0f;
        float frequency = 0.0f;
        int32_t function = 0;
    };

    struct File
    {
        bool ok = false;      ///< a chunked file whose chunks fit it
        uint32_t version = 0; ///< MVER
        std::vector<Record> points;
        std::vector<Record> spots;
        std::vector<Animation> animations;
        uint32_t pointStride = 0; ///< 0x38 (MPL3) or 0x34 (MPL2); 0 without point lights
        uint32_t otherChunks = 0; ///< chunks not read (MTEX, MPLT of older files, ...)
    };

    /// The chunks of a light file (the tags are stored reversed, as in every map file). A version 18 file holds MVER alone.
    /// A file cut short gives the whole chunks before the cut, with ok false.
    File Parse(std::span<const uint8_t> bytes);
}
