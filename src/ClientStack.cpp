// SPDX-License-Identifier: GPL-3.0-or-later

#include "ClientStack.hpp"

#include <wxl/offsets/CGxDeviceD3d.hpp>

#include <windows.h>

#include <algorithm>
#include <cstdio>

namespace scene
{
    namespace
    {
        namespace dev = wxl::offsets::CGxDeviceD3d;

        // CGxDeviceD3d::ISceneBegin tests the device and resets it at the start of a frame after a lost one. The SDK has no
        // size for it: it ends where the next function, ISceneEnd, starts.
        constexpr uintptr_t kSceneBegin = dev::ISceneBegin, kSceneBeginEnd = dev::ISceneEnd;
    }

    std::string ClientCallers(uint32_t& sceneBegins)
    {
        sceneBegins = 0;
        const auto  base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt   = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        const uintptr_t codeBegin = base + nt->OptionalHeader.BaseOfCode;
        const uintptr_t codeEnd   = codeBegin + nt->OptionalHeader.SizeOfCode;
        const auto*     tib       = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
        const uintptr_t here      = reinterpret_cast<uintptr_t>(&tib) & ~static_cast<uintptr_t>(3);
        const uintptr_t top       = std::min<uintptr_t>(reinterpret_cast<uintptr_t>(tib->StackBase), here + 512 * 1024);

        std::string out;
        int         listed = 0;
        for (uintptr_t at = here; at + sizeof(uintptr_t) <= top; at += sizeof(uintptr_t))
        {
            const uintptr_t value = *reinterpret_cast<const uintptr_t*>(at);
            if (value < codeBegin + 6 || value >= codeEnd) continue;
            const auto* code = reinterpret_cast<const uint8_t*>(value);
            const auto  indirect = [](uint8_t op, uint8_t modrm) { return op == 0xFF && ((modrm >> 3) & 7) == 2; };
            const bool  call = code[-5] == 0xE8 || indirect(code[-6], code[-5]) || indirect(code[-3], code[-2]) ||
                              indirect(code[-2], code[-1]);
            if (!call) continue;
            if (value > kSceneBegin && value < kSceneBeginEnd) ++sceneBegins;
            if (listed < 32)
            {
                char text[12];
                std::snprintf(text, sizeof text, "%s%08X", listed ? " " : "", static_cast<unsigned>(value));
                out += text;
                ++listed;
            }
        }
        return out.empty() ? std::string("none found") : out;
    }
}
