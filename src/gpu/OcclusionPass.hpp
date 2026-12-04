// SPDX-License-Identifier: GPL-3.0-or-later
// What the passes of the occlusion share across its source files.

#pragma once

struct IDirect3DDevice9;

namespace scene
{
    /// Everything a pass of the occlusion needs set, whatever the client left. The state block puts it all back.
    void SetCommonState(IDirect3DDevice9* device);
}
