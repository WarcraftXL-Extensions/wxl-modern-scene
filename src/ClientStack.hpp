// SPDX-License-Identifier: GPL-3.0-or-later
// A look at the client's call stack, for the log.

#pragma once

#include <cstdint>
#include <string>

namespace scene
{
    /// The client's return addresses on this thread's stack, innermost first: the values on the stack that point into the
    /// client's code just past a call instruction. A heuristic (a stale value can pass), for the log only. `sceneBegins`
    /// counts those inside CGxDeviceD3d::ISceneBegin: more than one means it was entered again from below itself.
    std::string ClientCallers(uint32_t& sceneBegins);
}
