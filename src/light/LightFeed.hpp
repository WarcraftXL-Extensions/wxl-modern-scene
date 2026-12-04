// SPDX-License-Identifier: GPL-3.0-or-later
// The client's light feed: DayNight::LoadLightingBands answered from the retail tables for the retail sets, the retail zone
// light polygons added to the client's near lights after DayNight::FindAndAddZoneLight, and a note of the client's own
// light rows before the retail ones are joined. Everything else is the client's.

#pragma once

#include "LightSettings.hpp"

#include <wxl/Intercept.hpp>

#include <cstdint>

namespace scene::light
{
    class Feed
    {
    public:
        /// Follows the three client functions. `settings` outlives the feed and is read at each call. A function that
        /// cannot be followed is logged and left to the client.
        void Start(const LightSettings* settings);

    private:
        wxl::Interception m_ownRows;
        wxl::Interception m_bands;
        wxl::Interception m_zones;
    };

    /// Whether a retail set was served from the retail tables in the last second (the client's lighting runs each frame),
    /// and the last one's id (retail's, 1:1): the world is lit by the retail tables.
    bool RetailServed(uint32_t* retailParamsId = nullptr);
}
