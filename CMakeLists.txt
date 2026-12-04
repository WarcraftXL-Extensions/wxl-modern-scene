# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(wxl-modern-scene VERSION 0.1.0 LANGUAGES CXX)

find_package(WarcraftXL 1.3 CONFIG REQUIRED)

# The depth maths, the life of the targets and the occlusion from an earlier frame's depth: no client, no device. The
# DLL and the tests link them.
add_library(wxl-modern-scene-core STATIC
    src/scene/Depth.cpp
    src/scene/Targets.cpp
    src/occlusion/Occlusion.cpp
    src/occlusion/Verify.cpp)
target_include_directories(wxl-modern-scene-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
set_target_properties(wxl-modern-scene-core PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The programs: programs/*.hlsl compiled at build time by fxc.exe (Windows SDK) to shader model 3.0 and embedded as byte
# arrays in generated headers (build tree).
file(GLOB _WXL_FXC_CANDIDATES "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/*/x86/fxc.exe"
     "C:/Program Files (x86)/Windows Kits/10/bin/*/x86/fxc.exe")
list(SORT _WXL_FXC_CANDIDATES)
list(REVERSE _WXL_FXC_CANDIDATES)
set(_WXL_FXC_DIRS "")
foreach(candidate IN LISTS _WXL_FXC_CANDIDATES)
    get_filename_component(dir "${candidate}" DIRECTORY)
    list(APPEND _WXL_FXC_DIRS "${dir}")
endforeach()
find_program(WXL_FXC NAMES fxc fxc.exe HINTS ${_WXL_FXC_DIRS} DOC "The Windows SDK's shader compiler")
if(NOT WXL_FXC)
    message(FATAL_ERROR "wxl-modern-scene needs fxc.exe (Windows SDK; WXL_FXC) to build its programs")
endif()
set(WXL_SCENE_PROGRAM_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/programs")
set(WXL_SCENE_PROGRAM_HEADERS)
# wxl_scene_program(<header name> <hlsl file> <entry> <profile> <variable>)
function(wxl_scene_program header file entry profile variable)
    set(in  "${CMAKE_CURRENT_SOURCE_DIR}/programs/${file}")
    set(out "${WXL_SCENE_PROGRAM_DIR}/${header}")
    add_custom_command(OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${WXL_SCENE_PROGRAM_DIR}"
        COMMAND "${WXL_FXC}" /nologo /T ${profile} /E ${entry} /O3 /Vn ${variable} /Fh "${out}" "${in}"
        DEPENDS "${in}"
        COMMENT "fxc ${file} (${entry}, ${profile})" VERBATIM)
    set(WXL_SCENE_PROGRAM_HEADERS ${WXL_SCENE_PROGRAM_HEADERS} "${out}" PARENT_SCOPE)
endfunction()
wxl_scene_program(Fullscreen.vs.h   Fullscreen.hlsl main        vs_3_0 g_vsFullscreen)
wxl_scene_program(Normals.ps.h      Normals.hlsl    main        ps_3_0 g_psNormals)
wxl_scene_program(DebugDepth.ps.h   Debug.hlsl      DepthMain   ps_3_0 g_psDebugDepth)
wxl_scene_program(DebugNormals.ps.h Debug.hlsl      NormalsMain ps_3_0 g_psDebugNormals)
wxl_scene_program(OcclusionBlocks.ps.h Occlusion.hlsl BlocksMain ps_3_0 g_psOcclusionBlocks)
wxl_scene_program(OcclusionBox.vs.h    Occlusion.hlsl BoxVertex  vs_3_0 g_vsOcclusionBox)
wxl_scene_program(OcclusionBox.ps.h    Occlusion.hlsl BoxPixel   ps_3_0 g_psOcclusionBox)
add_custom_target(wxl-modern-scene-programs DEPENDS ${WXL_SCENE_PROGRAM_HEADERS})

wxl_add_extension(wxl-modern-scene
    SOURCES
        src/Module.cpp
        src/Runtime.cpp
        src/OcclusionRuntime.cpp
        src/api/Service.cpp
        src/gpu/SceneGpu.cpp
        src/gpu/OcclusionGpu.cpp
    MANIFEST wxl.json
    SETTINGS src/SceneSettings.hpp
    LINK WarcraftXL::game wxl-modern-scene-core)
target_include_directories(wxl-modern-scene PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${WXL_SCENE_PROGRAM_DIR}")
add_dependencies(wxl-modern-scene wxl-modern-scene-programs)
target_compile_definitions(wxl-modern-scene PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

enable_testing()
wxl_add_load_test(wxl-modern-scene ARGS
    --expect-log "wxl-modern-scene: service wxl.scene v1 published; the depth is captured from the first world pass"
    --expect-log "wxl-modern-scene: service wxl.scene.occlusion v1 published")
add_subdirectory(tests)
