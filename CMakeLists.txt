# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(wxl-modern-scene LANGUAGES CXX)

find_package(WarcraftXL 1.2 CONFIG REQUIRED)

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

# The light feed's maths and bookkeeping: the retail lighting state as the client's CurrentLight, the fog in the client's
# terms, the zone light blends, where a light record comes from. No client code. The DLL and the tests link it.
add_library(wxl-modern-scene-light STATIC
    src/light/FogModel.cpp
    src/light/LightBands.cpp
    src/light/LightOrigin.cpp
    src/light/ZoneLights.cpp)
set_target_properties(wxl-modern-scene-light PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(wxl-modern-scene-light PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(wxl-modern-scene-light PUBLIC WarcraftXL::sdk)

# The Direct3D 9 side: the passes of the scene and of the occlusion, and the programs. programs/*.hlsl are embedded as
# text (wxl_embed_text) and compiled at run time by wxl/d3d9/Programs.hpp; no shader compiler is needed to build. The DLL
# and the GPU tests link it.
add_library(wxl-modern-scene-gpu STATIC
    src/gpu/Programs.cpp
    src/gpu/SceneGpu.cpp
    src/gpu/OcclusionGpu.cpp
    src/gpu/OcclusionBoxes.cpp
    src/gpu/OcclusionTimers.cpp)
set_target_properties(wxl-modern-scene-gpu PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_definitions(wxl-modern-scene-gpu PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(wxl-modern-scene-gpu PUBLIC wxl-modern-scene-core WarcraftXL::sdk)
wxl_embed_text(wxl-modern-scene-gpu Fullscreen.hlsl.hpp kFullscreenHlsl "${CMAKE_CURRENT_SOURCE_DIR}/programs/Fullscreen.hlsl")
wxl_embed_text(wxl-modern-scene-gpu Normals.hlsl.hpp    kNormalsHlsl    "${CMAKE_CURRENT_SOURCE_DIR}/programs/Normals.hlsl")
wxl_embed_text(wxl-modern-scene-gpu Debug.hlsl.hpp      kDebugHlsl      "${CMAKE_CURRENT_SOURCE_DIR}/programs/Debug.hlsl")
wxl_embed_text(wxl-modern-scene-gpu Occlusion.hlsl.hpp  kOcclusionHlsl  "${CMAKE_CURRENT_SOURCE_DIR}/programs/Occlusion.hlsl")

wxl_add_extension(wxl-modern-scene
    SOURCES
        src/Module.cpp
        src/Runtime.cpp
        src/ClientStack.cpp
        src/OcclusionRuntime.cpp
        src/api/Service.cpp
        src/light/LightFeed.cpp
    MANIFEST wxl.json
    SETTINGS src/SceneSettings.hpp src/LightSettings.hpp
    LINK WarcraftXL::game wxl-modern-scene-gpu wxl-modern-scene-light)
target_include_directories(wxl-modern-scene PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

enable_testing()
wxl_add_load_test(wxl-modern-scene ARGS
    --expect-log "wxl-modern-scene: service wxl.scene v1 published; the depth is captured from the first world pass"
    --expect-log "wxl-modern-scene: service wxl.scene.occlusion v1 published")
add_subdirectory(tests)
