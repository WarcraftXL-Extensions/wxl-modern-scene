// SPDX-License-Identifier: GPL-3.0-or-later
// Who asked the client for a draw's lights.

#pragma once

#include <cstddef>
#include <cstdint>

namespace scene::maplight
{
    enum class Kind : uint8_t
    {
        Model,   ///< a model's lighting setup: models, map and map object doodads
        Group,   ///< a map object group, by its sphere
        Terrain, ///< a terrain chunk, 3 kept by the client
        Clutter, ///< the ground clutter (detail doodads)
        Liquid,  ///< a liquid
        Other,
        Count,
    };

    inline constexpr size_t kKinds = static_cast<size_t>(Kind::Count);
    inline constexpr const char* kKindName[kKinds] = {"model", "map object group", "terrain chunk", "ground clutter", "liquid", "other"};
}
