# SPDX-License-Identifier: GPL-3.0-or-later
# ctest: the depth linearisation, the normals rebuilt from made-up depths, and the life of the targets across a lost
# device, a reset, a resize and a multisampled back buffer (a recording stand-in for the device).

wxl_add_unit_test(wxl-modern-scene-depth-test SOURCES DepthTest.cpp LINK wxl-modern-scene-core)
wxl_add_unit_test(wxl-modern-scene-lifecycle-test SOURCES LifecycleTest.cpp LINK wxl-modern-scene-core)
# The occlusion: made-up worlds ray cast at full resolution, cameras that move, turn, jump and age; the verifier.
wxl_add_unit_test(wxl-modern-scene-occlusion-test SOURCES OcclusionTest.cpp LINK wxl-modern-scene-core)
wxl_add_unit_test(wxl-modern-scene-verify-test SOURCES VerifyTest.cpp LINK wxl-modern-scene-core)

# The programs are the ones the DLL embeds, compiled at run time: a compile that fails fails the test (skipped, code 77,
# without d3dcompiler_47.dll), and this checks their version tokens.
wxl_add_unit_test(wxl-modern-scene-programs-test SOURCES ProgramsTest.cpp LINK wxl-modern-scene-gpu)
set_tests_properties(wxl-modern-scene-programs-test PROPERTIES SKIP_RETURN_CODE 77)

# On a real Direct3D 9 device (skipped, code 77, without a hardware one): INTZ offered, a drawn depth read back by the
# normal pass, the client's targets left as found, and a Reset (refused by D3D9 while a default-pool resource lives).
wxl_add_unit_test(wxl-modern-scene-gpu-test SOURCES GpuTest.cpp LINK wxl-modern-scene-gpu d3d9 user32)
set_tests_properties(wxl-modern-scene-gpu-test PROPERTIES SKIP_RETURN_CODE 77)

# The occlusion on a real Direct3D 9 device (skipped, code 77, without a hardware one or INTZ): the GPU's blocks against
# BlockOf, the copy ordered without waiting, the verification queries, the timestamps, a Reset.
wxl_add_unit_test(wxl-modern-scene-occlusion-gpu-test SOURCES OcclusionGpuTest.cpp LINK wxl-modern-scene-gpu d3d9 user32)
set_tests_properties(wxl-modern-scene-occlusion-gpu-test PROPERTIES SKIP_RETURN_CODE 77)
