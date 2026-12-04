// SPDX-License-Identifier: GPL-3.0-or-later
// The programs the DLL embeds: the seven of programs/*.hlsl and the colour grading's two (programs/ColorGrade.hlsl)
// compile to shader model 3.0 bytecode through wxl/d3d9/Programs.hpp, a source that does not compile says why, and the
// macros of a compile are defined. Skipped (77) without d3dcompiler_47.dll.

#include "Check.hpp"

#include "gpu/Programs.hpp"
#include "post/GradePrograms.hpp"

#include <wxl/d3d9/Programs.hpp>

#include <cstdint>
#include <cstdio>
#include <string>

using check::Check;

namespace
{
    constexpr uint32_t kVertex30 = 0xFFFE0300u; ///< the version token of a vs_3_0 program
    constexpr uint32_t kPixel30  = 0xFFFF0300u; ///< the version token of a ps_3_0 program

    struct Expected
    {
        scene::Program program;
        uint32_t       token;
        const char*    name;
    };

    constexpr Expected kExpected[] = {
        { scene::Program::Fullscreen, kVertex30, "Fullscreen is a vs_3_0 program" },
        { scene::Program::Normals, kPixel30, "Normals is a ps_3_0 program" },
        { scene::Program::DebugDepth, kPixel30, "DebugDepth is a ps_3_0 program" },
        { scene::Program::DebugNormals, kPixel30, "DebugNormals is a ps_3_0 program" },
        { scene::Program::OcclusionBlocks, kPixel30, "OcclusionBlocks is a ps_3_0 program" },
        { scene::Program::OcclusionBoxVertex, kVertex30, "OcclusionBoxVertex is a vs_3_0 program" },
        { scene::Program::OcclusionBoxPixel, kPixel30, "OcclusionBoxPixel is a ps_3_0 program" },
    };
}

int main()
{
    if (!wxl::d3d9::CompilerAvailable())
    {
        std::printf("skip: d3dcompiler_47.dll is not available\n");
        return 77;
    }

    scene::Programs& programs = scene::Programs::Get();
    Check(programs.GetState() == scene::Programs::State::Pending, "nothing is compiled before OnStart");
    Check(programs.Code(scene::Program::Fullscreen) == nullptr, "and no bytecode is offered");

    uint32_t reported = 0;
    const bool compiled = programs.Compile([&reported](uint32_t done, uint32_t, const char*) { reported = done; });
    Check(compiled, "the programs compile");
    if (!compiled) std::printf("     %s\n", programs.Error().c_str());
    Check(reported == static_cast<uint32_t>(scene::Program::Count), "the progress reaches the last program");
    Check(programs.GetState() == scene::Programs::State::Ready, "the state is Ready");
    for (const Expected& expected : kExpected)
    {
        const auto* code = static_cast<const uint32_t*>(programs.Code(expected.program));
        Check(code && code[0] == expected.token, expected.name);
    }

    scene::post::GradePrograms& grade = scene::post::GradePrograms::Get();
    Check(!grade.Ready() && grade.Vertex() == nullptr, "the colour grading's programs: none before OnStart");
    const bool graded = grade.Compile();
    Check(graded, "the colour grading's programs compile");
    if (!graded) std::printf("     %s\n", grade.Error().c_str());
    const auto* gradeVertex = static_cast<const uint32_t*>(grade.Vertex());
    const auto* gradePixel  = static_cast<const uint32_t*>(grade.Pixel());
    Check(gradeVertex && gradeVertex[0] == kVertex30 && gradePixel && gradePixel[0] == kPixel30,
          "ColorGrade.hlsl gives a vs_3_0 program (VERTEX 1) and a ps_3_0 one");

    const wxl::d3d9::Program bad = wxl::d3d9::CompileProgram("float4 main( {", "main", "ps_3_0", {}, "bad.hlsl");
    Check(!bad && !bad.error.empty(), "a source that does not compile answers the compiler's text");
    if (!bad.error.empty()) std::printf("     %s\n", bad.error.c_str());

    const wxl::d3d9::Macro macros[] = { { "TINT", "float4(1.0, 0.5, 0.0, 1.0)" } };
    const std::string      source   = "float4 main() : COLOR { return TINT; }";
    Check(!wxl::d3d9::CompileProgram(source, "main", "ps_3_0"), "an undefined macro fails the compile");
    const wxl::d3d9::Program defined = wxl::d3d9::CompileProgram(source, "main", "ps_3_0", macros, "tint.hlsl");
    Check(defined && defined.Code()[0] == kPixel30, "a defined macro compiles");

    return check::Finish();
}
