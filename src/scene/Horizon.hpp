// SPDX-License-Identifier: GPL-3.0-or-later
// The horizon budget: how many map object groups the draw of the client's horizon list holds in one frame, as the
// extension that draws it says (wxl.scene's SetHorizonBudget and GetHorizonBudget). No client, no device.

#pragma once

#include <cstdint>

namespace scene::horizon
{
    /// The extension that draws the horizon list itself holds `maxGroups` groups in a frame; 0: no bound. The last call
    /// wins. Any thread.
    void __cdecl SetBudget(uint32_t maxGroups);

    /// The groups the horizon draw holds in a frame: the client's own (WXL_SCENE_HORIZON_CLIENT_GROUPS) until
    /// SetBudget is called; 0: no bound. Any thread.
    uint32_t __cdecl Budget();
}
