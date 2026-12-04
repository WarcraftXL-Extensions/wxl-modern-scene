// SPDX-License-Identifier: GPL-3.0-or-later
// The scene's seven programs: the HLSL of programs/ is embedded as text at build time, compiled to shader model 3.0 at
// OnStart (no device needed), and kept as bytecode until a device exists and creates its shaders from it.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace scene
{
    enum class Program : uint32_t
    {
        Fullscreen,         ///< vertex: the full-target quad of every pass
        Normals,            ///< pixel: the view-space normals from the depth
        DebugDepth,         ///< pixel: the depth view
        DebugNormals,       ///< pixel: the normals view
        OcclusionBlocks,    ///< pixel: the blocks of a snapshot
        OcclusionBoxVertex, ///< vertex: a box, its corners relative to the eye
        OcclusionBoxPixel,  ///< pixel: a box in its colour
        Count
    };

    class Programs
    {
    public:
        enum class State
        {
            Pending, ///< not compiled yet
            Ready,   ///< every program compiled
            Failed,  ///< one did not compile (Error says why); the others are not kept
        };

        /// Called after each program: how many are done, of how many, and the name of the one just done.
        using Progress = std::function<void(uint32_t done, uint32_t total, const char* name)>;

        static Programs& Get();

        /// Compiles every program, once. A failure is logged and stops the compile. True when all are ready.
        bool Compile(const Progress& progress = {});

        State              GetState() const { return m_state; }
        const std::string& Error() const { return m_error; }

        /// The shader model 3.0 bytecode of a program (the DWORD array CreateVertexShader and CreatePixelShader take),
        /// or null until every program is compiled.
        const void* Code(Program program) const;

    private:
        Programs() = default;

        State       m_state = State::Pending;
        std::string m_error;
        /// The bytecode of each program, 32-bit words.
        std::array<std::vector<uint32_t>, static_cast<size_t>(Program::Count)> m_code;
    };
}
