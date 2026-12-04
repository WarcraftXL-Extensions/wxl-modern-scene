// SPDX-License-Identifier: GPL-3.0-or-later
// What the scene extension does and how it shows itself. Every setting takes effect at once, except where noted.

#pragma once

#include <wxl/Annotate.hpp>

struct WXL_SETTINGS("Scene") SceneSettings
{
    /// Make the world's depth and normals readable for other extensions. Off: the client draws with its own depth
    /// buffer, untouched, and the wxl.scene service answers that nothing is available.
    WXL_SETTING() bool Enabled = true;
    /// Make the view-space normals too (from the depth, in one pass over the screen, once a frame). Off: depth only.
    WXL_SETTING() bool Normals = true;
    /// The normals are made at 1/n of the screen size per side: 1 full size, 2 half (a quarter of the pixels), up to 4.
    WXL_SETTING(range(1, 4), step = 1) int NormalDivisor = 1;
    /// Draw a view over the whole screen after the world, to check it in game: 0 nothing, 1 the depth (near is white),
    /// 2 the normals (colours).
    WXL_SETTING(range(0, 2), step = 1) int Debug = 0;
    /// The distance, in yards, that the depth view shows as black.
    WXL_SETTING(range(10, 2000), step = 10) float DebugRange = 200.0f;
    /// Ask the client to leave multisampling at the next reset of its device (changing the resolution, the window mode,
    /// leaving and entering the game): a readable depth cannot be multisampled, so with gxMultisample above 1 the
    /// scene is unavailable. Off: the player's choice stays, and the scene waits for gxMultisample 1.
    WXL_SETTING() bool DropMultisampling = false;
    /// Bind the readable depth next to a multisampled back buffer anyway. Direct3D 9 requires them to match and INTZ
    /// cannot be multisampled, so this is undefined: some drivers write the depth correctly, others may draw
    /// garbage or fail. Off: the scene is unavailable while gxMultisample is above 1.
    WXL_SETTING() bool TryMultisampled = false;
    /// Offer the occlusion (wxl.scene.occlusion): the depth of the terrain and the map objects, taken by the scene itself at
    /// the end of the client's map object groups pass while an extension tests boxes, in blocks of 8 pixels and read back
    /// without waiting for the GPU, moved into the camera of the frames that follow, to tell which boxes are surely hidden.
    /// Off: every box is answered "may be seen" and nothing is drawn or copied for it.
    WXL_SETTING() bool Occlusion = true;
    /// Boxes called hidden that are checked each frame by an occlusion query against the depth of that very frame, read
    /// back frames later: a box found seen is counted as a miss and handed back to its consumer. 0: no check.
    WXL_SETTING(range(0, 64), step = 1) int OcclusionVerify = 16;
};
