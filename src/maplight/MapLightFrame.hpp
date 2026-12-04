// SPDX-License-Identifier: GPL-3.0-or-later
// The map lights of the world's map: the map's light file read when the world enters a map, the lights made once for it, their
// colours written each world frame, the draws' lights chosen after the client's own selection, and the service published
// (wxl.maplight).

#pragma once

#include "MapLightSettings.hpp"

namespace scene::maplight
{
    /// `settings` outlives this and is read at each world frame.
    void Start(const MapLightSettings* settings);

    /// The start of a world frame (OnWorldRender): the settings followed, a new map's file read and its lights made, the
    /// colours written, the minute's lines told.
    void WorldFrame();

    /// The world is left: the map's count told.
    void WorldLeave();
}
