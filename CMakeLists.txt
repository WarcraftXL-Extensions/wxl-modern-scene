# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(wxl-modern-scene LANGUAGES CXX)

find_package(WarcraftXL 1.2 CONFIG REQUIRED)

# The depth maths, the life of the targets, the horizon budget, when the occluders' depth is taken and the occlusion from an
# earlier frame's depth: no client, no device. The DLL and the tests link them.
add_library(wxl-modern-scene-core STATIC
    src/scene/Depth.cpp
    src/scene/Targets.cpp
    src/scene/Horizon.cpp
    src/occlusion/Capture.cpp
    src/occlusion/Occlusion.cpp
    src/occlusion/Verify.cpp)
target_include_directories(wxl-modern-scene-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
set_target_properties(wxl-modern-scene-core PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# The occlusion's counters are the SDK's (wxl/abi/SceneOcclusion.h).
target_link_libraries(wxl-modern-scene-core PUBLIC WarcraftXL::sdk)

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

# The fog state's maths and bookkeeping: the fog record from the light state, the opaque distance and the ramp row, the
# light state held at the camera, the view's end rules, the fog styles. No client code. The DLL and the tests link it.
add_library(wxl-modern-scene-fog STATIC
    src/fog/FogState.cpp
    src/fog/FogStyles.cpp
    src/fog/LightHold.cpp
    src/fog/RetailFogModel.cpp
    src/fog/ViewFog.cpp)
set_target_properties(wxl-modern-scene-fog PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(wxl-modern-scene-fog PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(wxl-modern-scene-fog PUBLIC wxl-modern-scene-light WarcraftXL::sdk)

# The map lights' maths and bookkeeping: the retail map's light file read, the lights made from it (the client's point lights and
# the rows the vertex programs read), which lights a draw, a box or a chunk is offered, the answers kept from one frame to the
# next, and the wxl.maplight table. No client code. The DLL and the tests link it. The contract's headers are the SDK's
# (wxl/abi/MapLight.h, wxl/MapLight.hpp).
add_library(wxl-modern-scene-maplight STATIC
    src/maplight/LightFile.cpp
    src/maplight/LightMath.cpp
    src/maplight/LightGrids.cpp
    src/maplight/Pool.cpp
    src/maplight/Probe.cpp
    src/maplight/State.cpp
    src/maplight/Queries.cpp
    src/maplight/Choose.cpp
    src/maplight/Table.cpp)
set_target_properties(wxl-modern-scene-maplight PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(wxl-modern-scene-maplight PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(wxl-modern-scene-maplight PUBLIC WarcraftXL::sdk)

# The colour grading's maths: a lookup strip sampled, the pass's weights, the table a light state asks for, the fade from
# one table to the next, the BLP header of a strip. No client code. The DLL and the tests link it.
add_library(wxl-modern-scene-post STATIC
    src/post/ColorGrade.cpp)
set_target_properties(wxl-modern-scene-post PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(wxl-modern-scene-post PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(wxl-modern-scene-post PUBLIC WarcraftXL::sdk)

# The Direct3D 9 side: the passes of the scene and of the occlusion, and the programs, the colour grading's among them.
# programs/*.hlsl are embedded as text (wxl_embed_text) and compiled at run time by wxl/d3d9/Programs.hpp; no shader
# compiler is needed to build. The DLL and the GPU tests link it.
add_library(wxl-modern-scene-gpu STATIC
    src/gpu/Programs.cpp
    src/post/GradePrograms.cpp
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
wxl_embed_text(wxl-modern-scene-gpu ColorGrade.hlsl.hpp kColorGradeHlsl "${CMAKE_CURRENT_SOURCE_DIR}/programs/ColorGrade.hlsl")

# The native programs (shaders/native/*.hlsl, *.hlsli: the colour grading's, the ambient occlusion's, the sun shafts')
# are read by a renderer that draws the client's GX stream itself (wxl.gxnative) as SPIR-V files beside the DLL,
# Extensions/wxl-modern-scene/shaders/<name>.spv (<name>.cs.spv for a compute program). This build does not make them: the
# passes that use them are off (the colour grading's native pass) or off by default (RetailAmbientOcclusion,
# RetailSunShafts).

wxl_add_extension(wxl-modern-scene
    SOURCES
        src/Module.cpp
        src/Runtime.cpp
        src/ClientStack.cpp
        src/OcclusionRuntime.cpp
        src/api/Service.cpp
        src/light/LightFeed.cpp
        src/fog/FogFrame.cpp
        src/fog/FogStyleFile.cpp
        src/fog/ViewDistance.cpp
        src/maplight/MapLightFrame.cpp
        src/maplight/MapLightReport.cpp
        src/maplight/MapLightSelect.cpp
        src/post/GradePass.cpp
        src/post/GradeTables.cpp
        src/post/NativeAo.cpp
        src/post/SunShafts.cpp
        src/post/PostFrame.cpp
    MANIFEST wxl.json
    SETTINGS src/SceneSettings.hpp src/LightSettings.hpp src/FogSettings.hpp src/MapLightSettings.hpp src/post/PostSettings.hpp
    LINK WarcraftXL::game wxl-modern-scene-gpu wxl-modern-scene-light wxl-modern-scene-fog wxl-modern-scene-maplight
         wxl-modern-scene-post)
target_include_directories(wxl-modern-scene PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
# windows.h, included by the fog state's, the map lights' and the colour grading's files, must not define min and max.
target_compile_definitions(wxl-modern-scene PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

enable_testing()

# The native programs (wxl.gxnative, run by the Vulkan renderer): shaders/native/*.hlsl to SPIR-V beside the DLL.
wxl_add_native_programs(wxl-modern-scene NAME wxl-modern-scene DIR shaders/native)

wxl_add_load_test(wxl-modern-scene ARGS
    --expect-log "wxl-modern-scene: service wxl.scene v1 published; the depth is captured from the first world pass"
    --expect-log "wxl-modern-scene: service wxl.scene.occlusion v1 published"
    --expect-log "wxl-modern-scene: service wxl.scene.fog v1 published; the state is computed at the start of each world frame"
    --expect-log "wxl-modern-scene: service wxl.maplight v1 published; the map's lights are read when the world enters a map")
add_subdirectory(tests)
