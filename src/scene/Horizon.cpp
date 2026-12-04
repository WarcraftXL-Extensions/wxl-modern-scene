// SPDX-License-Identifier: GPL-3.0-or-later

#include "scene/Horizon.hpp"

#include <wxl/abi/Scene.h>

#include <atomic>

namespace scene::horizon
{
    namespace
    {
        std::atomic<uint32_t> g_budget{WXL_SCENE_HORIZON_CLIENT_GROUPS};
    }

    void __cdecl SetBudget(uint32_t maxGroups) { g_budget.store(maxGroups, std::memory_order_relaxed); }

    uint32_t __cdecl Budget() { return g_budget.load(std::memory_order_relaxed); }
}
