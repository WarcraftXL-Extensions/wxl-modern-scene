// SPDX-License-Identifier: GPL-3.0-or-later

#include "gpu/Programs.hpp"

// The HLSL of programs/, embedded at build time by wxl_embed_text.
#include "Debug.hlsl.hpp"
#include "Fullscreen.hlsl.hpp"
#include "Normals.hlsl.hpp"
#include "Occlusion.hlsl.hpp"

#include <wxl/Log.hpp>
#include <wxl/d3d9/Programs.hpp>

#include <cstddef>
#include <string_view>
#include <utility>

namespace scene
{
    namespace
    {
        struct Source
        {
            const char* file;
            const char* text;
            size_t      size;
            const char* entry;
            const char* profile;
        };

        /// One row per Program, in its order.
        constexpr Source kSources[static_cast<size_t>(Program::Count)] = {
            { "Fullscreen.hlsl", kFullscreenHlsl, sizeof kFullscreenHlsl - 1, "main", "vs_3_0" },
            { "Normals.hlsl", kNormalsHlsl, sizeof kNormalsHlsl - 1, "main", "ps_3_0" },
            { "Debug.hlsl", kDebugHlsl, sizeof kDebugHlsl - 1, "DepthMain", "ps_3_0" },
            { "Debug.hlsl", kDebugHlsl, sizeof kDebugHlsl - 1, "NormalsMain", "ps_3_0" },
            { "Occlusion.hlsl", kOcclusionHlsl, sizeof kOcclusionHlsl - 1, "BlocksMain", "ps_3_0" },
            { "Occlusion.hlsl", kOcclusionHlsl, sizeof kOcclusionHlsl - 1, "BoxVertex", "vs_3_0" },
            { "Occlusion.hlsl", kOcclusionHlsl, sizeof kOcclusionHlsl - 1, "BoxPixel", "ps_3_0" },
        };
    }

    Programs& Programs::Get()
    {
        static Programs* instance = new Programs; // never destroyed: the device is gone before the statics are
        return *instance;
    }

    bool Programs::Compile(const Progress& progress)
    {
        if (m_state != State::Pending) return m_state == State::Ready;

        std::array<std::vector<uint32_t>, static_cast<size_t>(Program::Count)> code;
        constexpr uint32_t total = static_cast<uint32_t>(Program::Count);
        for (uint32_t index = 0; index < total; ++index)
        {
            const Source& source = kSources[index];
            wxl::d3d9::Program built = wxl::d3d9::CompileProgram(std::string_view(source.text, source.size), source.entry,
                                                                 source.profile, {}, source.file);
            if (!built)
            {
                m_error = std::string(source.file) + " " + source.entry + " (" + source.profile + "): " + built.error;
                m_state = State::Failed;
                wxl::Log::Warn("scene: the program {} ({}, {}) did not compile: {}", source.file, source.entry,
                               source.profile, built.error);
                return false;
            }
            code[index].assign(built.bytecode.begin(), built.bytecode.end());
            if (progress) progress(index + 1, total, source.entry);
        }
        m_code  = std::move(code);
        m_state = State::Ready;
        wxl::Log::Info("scene: {} programs compiled (shader model 3.0)", total);
        return true;
    }

    const void* Programs::Code(Program program) const
    {
        if (m_state != State::Ready || program >= Program::Count) return nullptr;
        return m_code[static_cast<size_t>(program)].data();
    }
}
