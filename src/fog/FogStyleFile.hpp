// SPDX-License-Identifier: GPL-3.0-or-later
// The fog styles of the game (FogStyles.hpp): fog_styles.json beside the DLL, looked at once a second and read again when its
// size or time changes (a file refused keeps the styles before it), the style at the camera chosen each frame and faded in
// over the file's fadeSeconds when the choice changes. No file: the retail fog. Lines "fog: styles:" in the log.

#pragma once

#include "fog/FogStyles.hpp"

#include <wxl/abi/Light.h>

#include <string>

namespace scene::fog::styles
{
    /// The styles on or off (RetailFogStyles): off, the retail fog whatever the file says. Followed live.
    void Configure(bool on);

    /// Once a frame, before the fog's record is made from `state`: the style at `where` applied to its fog columns.
    void Frame(WXL_LightState& state, const Where& where);

    /// The style the last Frame applied, in a line ("retail" when none).
    std::string Current();
}
