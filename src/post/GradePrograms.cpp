// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading's programs (see GradePrograms.hpp).

#include "post/GradePrograms.hpp"

// programs/ColorGrade.hlsl, embedded at build time by wxl_embed_text.
#include "ColorGrade.hlsl.hpp"

#include <wxl/Log.hpp>
#include <wxl/d3d9/Programs.hpp>

#include <string_view>

namespace scene::post
{
    namespace
    {
        constexpr std::string_view kSource(kColorGradeHlsl, sizeof kColorGradeHlsl - 1);
    }

    GradePrograms& GradePrograms::Get()
    {
        static GradePrograms* instance = new GradePrograms; // never destroyed: the device is gone before the statics are
        return *instance;
    }

    bool GradePrograms::Compile()
    {
        if (m_tried) return m_ready;
        m_tried = true;

        const wxl::d3d9::Macro vertexMacros[] = { { "VERTEX", "1" } };
        const wxl::d3d9::Program vertex = wxl::d3d9::CompileProgram(kSource, "main", "vs_3_0", vertexMacros, "ColorGrade.hlsl");
        const wxl::d3d9::Program pixel  = vertex ? wxl::d3d9::CompileProgram(kSource, "main", "ps_3_0", {}, "ColorGrade.hlsl")
                                                 : wxl::d3d9::Program{};
        if (!vertex || !pixel)
        {
            const char* profile = !vertex ? "vs_3_0, VERTEX 1" : "ps_3_0";
            m_error = std::string("ColorGrade.hlsl main (") + profile + "): " + (!vertex ? vertex.error : pixel.error);
            wxl::Log::Warn("color grading: the program ColorGrade.hlsl (main, {}) did not compile: {}; color grading off", profile,
                           !vertex ? vertex.error : pixel.error);
            return false;
        }
        m_vertex.assign(vertex.bytecode.begin(), vertex.bytecode.end());
        m_pixel.assign(pixel.bytecode.begin(), pixel.bytecode.end());
        m_ready = true;
        wxl::Log::Info("color grading: 2 programs compiled (shader model 3.0)");
        return true;
    }
}
