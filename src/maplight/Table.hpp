// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.maplight table, answered from the state the hooks and the frame feed (State::Instance()).

#pragma once

#include <wxl/abi/MapLight.h>

namespace scene::maplight
{
    /// The function table the extension publishes.
    const WXL_MapLightApi& Table();
}
