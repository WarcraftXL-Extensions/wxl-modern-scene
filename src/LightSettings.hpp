// SPDX-License-Identifier: GPL-3.0-or-later
// What the light feed does: the retail lighting tables (wxl.light) given to the client's own day and night code. The
// setting takes effect at once.

#pragma once

#include <wxl/Annotate.hpp>

struct WXL_SETTINGS("Light") LightSettings
{
    /// Feed the client's lighting from the retail tables: the bands of the retail light sets (colours, fog, water, sky)
    /// sampled by wxl.light instead of the client's LightIntBand and LightFloatBand rows, and the retail zone light
    /// polygons told to the client's near lights. Off: the client lights every set from its own bands, and only its own
    /// zone lights apply.
    WXL_SETTING() bool LightFeed = true;
};
