// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading's two programs: programs/ColorGrade.hlsl, embedded as text at build time and compiled to shader model
// 3.0 at OnStart (no device needed), VERTEX 1 for the vertex program and without it for the pixel program. Kept as bytecode
// until the pass makes its shaders on the device. A compile that fails is logged and leaves the colour grading off; the
// scene's own programs (gpu/Programs.hpp) do not depend on it.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace scene::post
{
    class GradePrograms
    {
    public:
        static GradePrograms& Get();

        /// Compiles both programs, once. A failure is logged with the compiler's text. True when both are ready.
        bool Compile();

        bool               Ready() const { return m_ready; }
        const std::string& Error() const { return m_error; }

        /// The vs_3_0 and ps_3_0 bytecode (the DWORD arrays CreateVertexShader and CreatePixelShader take), null until
        /// both are compiled.
        const void* Vertex() const { return m_ready ? m_vertex.data() : nullptr; }
        const void* Pixel() const { return m_ready ? m_pixel.data() : nullptr; }

    private:
        GradePrograms() = default;

        bool                  m_tried = false;
        bool                  m_ready = false;
        std::string           m_error;
        std::vector<uint32_t> m_vertex, m_pixel;
    };
}
