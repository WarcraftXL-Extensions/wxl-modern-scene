// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading pass: after the world is drawn and before the interface, the image is read back and moved through the
// lookup table of the light state (wxl.light's colorGradingFdid), on the IDirect3DDevice9 the client draws with, or, when a
// renderer draws the client's GX stream itself (wxl.gxnative Available()), as that renderer's native pass
// "wxl-modern-scene/grade" (shaders/native/grade.hlsl, a .spv file beside the DLL; not built in this version, so the
// native pass is off).

#pragma once

#include <cstdint>
#include <string>

namespace scene::post::grade
{
    /// The pass on or off (its programs compiled, post/GradePrograms.hpp) and a lookup table's FileDataID forced over the
    /// light state's (ColorGradingForce, 0: the light state's). Followed live. The intensity is fixed at 1.
    void Configure(bool on, uint32_t force);

    /// Once a frame, when the world is drawn and the interface is not: grades the image when a table is asked for.
    /// Nothing is drawn (no copy, no pass) while none is. `device` is the IDirect3DDevice9, null under a renderer of the GX
    /// stream.
    void Render(void* device);

    /// Before a device Reset: releases the pass's D3DPOOL_DEFAULT resources (the image copy, the tables). They are made
    /// again at their next use.
    void DeviceLost();
    /// The names of its default-pool objects alive now (the image copy, the tables), appended to `out`.
    void AliveDefault(std::string& out);
}
