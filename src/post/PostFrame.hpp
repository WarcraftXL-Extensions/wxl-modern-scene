// SPDX-License-Identifier: GPL-3.0-or-later
// The passes that act on the whole image, in the frame: the native ambient occlusion over the opaque world at the second
// liquid pass (before the height fog and the water other extensions draw there), then at the world's end the native sun
// shafts and the colour grading (after the fog and the water, before the interface). Their settings are followed live.

#pragma once

#include "post/PostSettings.hpp"

namespace scene::post
{
    /// Compiles the colour grading's programs (the pre-launch stage: no device yet) and follows `settings` (they outlive
    /// this).
    void Start(const PostSettings* settings);

    /// The settings changed: each pass takes them.
    void Follow();

    /// The world pass starts (OnWorldRender).
    void WorldRender();
    /// A liquid pass is about to draw (OnLiquidRender): the ambient occlusion at the second one (`passType` 1), in the world,
    /// the camera not under a liquid.
    void LiquidRender(int passType);
    /// The world is drawn and the interface is not (OnWorldRenderEnd): the sun shafts, then the colour grading. `device` is
    /// the IDirect3DDevice9, null under a renderer of the GX stream.
    void WorldRenderEnd(void* device);

    /// Before a device Reset (OnDeviceLost): the colour grading's default-pool objects released.
    void DeviceLost();
}
