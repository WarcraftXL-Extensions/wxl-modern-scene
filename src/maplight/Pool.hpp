// SPDX-License-Identifier: GPL-3.0-or-later
// One map's lights as made once from its file: the client's point lights (the records the client's own lighting keeps), and
// beside each its reach, brightness, cone and the grid they are found by. No client code: the two structures that follow are
// the client's layouts, written here with the places they are read at. Linked by the DLL and the tests.

#pragma once

#include "maplight/LightFile.hpp"
#include "maplight/LightGrids.hpp"
#include "maplight/LightMath.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace scene::maplight
{
    /// A point light of the client's scene (its model light class, 0x6C bytes): what its lighting reads of one.
    struct SceneLight
    {
        void* scene;          // 0x00: the scene of a model's light; null for ours
        uint32_t stamp;       // 0x04
        uint32_t type;        // 0x08: 0 direct, 1 point
        Vec3 position;        // 0x0C: game coordinates
        Vec3 viewPosition;    // 0x18: written by the client's camera space step
        Vec3 direction;       // 0x24
        Vec3 ambient;         // 0x30
        Vec3 colour;          // 0x3C: the direct colour
        Vec3 specular;        // 0x48
        float constant;       // 0x54
        float linear;         // 0x58
        float quadratic;      // 0x5C
        uint32_t visible;     // 0x60
        SceneLight** prev;    // 0x64: never linked
        SceneLight* next;     // 0x68
    };
    static_assert(sizeof(SceneLight) == 0x6C && offsetof(SceneLight, type) == 0x08 && offsetof(SceneLight, position) == 0x0C &&
                  offsetof(SceneLight, colour) == 0x3C && offsetof(SceneLight, constant) == 0x54 &&
                  offsetof(SceneLight, visible) == 0x60 && offsetof(SceneLight, prev) == 0x64 && offsetof(SceneLight, next) == 0x68);

    /// The client's lighting of one draw (its model lighting class): the draw's sphere and the lights it keeps.
    struct Lighting
    {
        uint8_t head[0x04];
        Vec3 centre;            // 0x04: the sphere's centre
        float radius;           // 0x10: and radius
        uint8_t middle[0x84 - 0x14];
        SceneLight* lights[4];  // 0x84
        float distance[4];      // 0x94: squared
        uint32_t count;         // 0xA4
    };
    static_assert(offsetof(Lighting, centre) == 0x04 && offsetof(Lighting, radius) == 0x10 && offsetof(Lighting, lights) == 0x84 &&
                  offsetof(Lighting, distance) == 0x94 && offsetof(Lighting, count) == 0xA4);

    /// A client light whose colour is under this on every channel adds nothing a vertex shows (8 bits a channel).
    inline constexpr float kDark = 0.5f / 255.0f;

    /// What a made light keeps beside its client light.
    struct Made
    {
        Vec3 colour;        ///< the file's colour * intensity, before the scale and the flicker
        int16_t animation;  ///< into the file's animations, -1 none
        uint32_t seed;      ///< the file's light id
    };

    struct Plan;

    /// One map's lights. Kept for the process: a model's lighting holds pointers to the lights it was given until it is lit
    /// again, so the lights are never freed.
    struct Pool
    {
        std::unique_ptr<SceneLight[]> lights;
        std::vector<Made> made;
        std::vector<float> starts;      ///< attenuationStart
        ReachGrid reach;                ///< by the cells their attenuationEnd covers
        std::vector<float> ends;        ///< attenuationEnd
        std::vector<float> brightness;  ///< Brightness(made colour), before the scale
        std::vector<Cone> cones;        ///< a spot's cone (SpotCone), zero for a point
        std::vector<uint8_t> spot;      ///< 1 a spot: given to the programs that read cones, never to the client's lighting
        bool keepable = false;          ///< its lights' indices fit the kept answers' 16 bits

        size_t Size() const { return made.size(); }
        bool Owns(const SceneLight* light) const { return light >= lights.get() && light < lights.get() + made.size(); }
        size_t IndexOf(const SceneLight* light) const { return static_cast<size_t>(light - lights.get()); }

        /// Whether the pool was made from these very lights (the same records in the same order): a map's file read again
        /// finds its lights made, and a changed file of the same name does not.
        bool Matches(const Plan& plan) const;
    };

    /// The lights `Rule` lets through, in the file's order (points, then spots).
    struct Plan
    {
        std::vector<const Record*> kept;
        uint32_t skipped[static_cast<size_t>(Skip::Count)] = {};
        uint32_t animated = 0; ///< kept lights with a running animation
    };

    Plan MakePlan(const File& file);

    /// The pool of a plan: null when it holds no light.
    std::unique_ptr<Pool> MakePool(const Plan& plan);
}
