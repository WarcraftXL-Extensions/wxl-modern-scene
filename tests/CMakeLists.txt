# SPDX-License-Identifier: GPL-3.0-or-later
# ctest: the depth linearisation, the normals rebuilt from made-up depths, and the life of the targets across a lost
# device, a reset, a resize and a multisampled back buffer (a recording stand-in for the device).

wxl_add_unit_test(wxl-modern-scene-depth-test SOURCES DepthTest.cpp LINK wxl-modern-scene-core)
wxl_add_unit_test(wxl-modern-scene-lifecycle-test SOURCES LifecycleTest.cpp LINK wxl-modern-scene-core)
# The occlusion: made-up worlds ray cast at full resolution, cameras that move, turn, jump and age; the verifier.
wxl_add_unit_test(wxl-modern-scene-occlusion-test SOURCES OcclusionTest.cpp LINK wxl-modern-scene-core)

# The shaders are the ones the DLL embeds: a compile that fails fails the build, and this checks their entry points.
add_test(NAME wxl-modern-scene-programs-built
    COMMAND ${CMAKE_COMMAND} -DDIR=${WXL_SCENE_PROGRAM_DIR} -P "${CMAKE_CURRENT_SOURCE_DIR}/ProgramsBuilt.cmake")

# On a real Direct3D 9 device (skipped, code 77, without a hardware one): INTZ offered, a drawn depth read back by the
# normal pass, the client's targets left as found, and a Reset (refused by D3D9 while a default-pool resource lives).
wxl_add_unit_test(wxl-modern-scene-gpu-test
    SOURCES GpuTest.cpp "${CMAKE_SOURCE_DIR}/src/gpu/SceneGpu.cpp"
    INCLUDE "${CMAKE_SOURCE_DIR}/src" "${WXL_SCENE_PROGRAM_DIR}"
    LINK wxl-modern-scene-core d3d9 user32)
add_dependencies(wxl-modern-scene-gpu-test wxl-modern-scene-programs)
set_tests_properties(wxl-modern-scene-gpu-test PROPERTIES SKIP_RETURN_CODE 77)

# The occlusion on a real Direct3D 9 device (skipped, code 77, without a hardware one or INTZ): the GPU's blocks against
# BlockOf, the copy ordered without waiting, the verification queries, the timestamps, a Reset.
wxl_add_unit_test(wxl-modern-scene-occlusion-gpu-test
    SOURCES OcclusionGpuTest.cpp "${CMAKE_SOURCE_DIR}/src/gpu/OcclusionGpu.cpp" "${CMAKE_SOURCE_DIR}/src/gpu/SceneGpu.cpp"
    INCLUDE "${CMAKE_SOURCE_DIR}/src" "${WXL_SCENE_PROGRAM_DIR}"
    LINK wxl-modern-scene-core d3d9 user32)
add_dependencies(wxl-modern-scene-occlusion-gpu-test wxl-modern-scene-programs)
set_tests_properties(wxl-modern-scene-occlusion-gpu-test PROPERTIES SKIP_RETURN_CODE 77)
