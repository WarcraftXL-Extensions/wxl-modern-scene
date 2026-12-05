# SPDX-License-Identifier: GPL-3.0-or-later
# ctest: the depth linearisation, the normals rebuilt from made-up depths, and the life of the targets across a lost
# device, a reset, a resize and a multisampled back buffer (a recording stand-in for the device).

wxl_add_unit_test(wxl-modern-scene-depth-test SOURCES DepthTest.cpp LINK wxl-modern-scene-core)
wxl_add_unit_test(wxl-modern-scene-lifecycle-test SOURCES LifecycleTest.cpp LINK wxl-modern-scene-core)
# The occlusion: made-up worlds ray cast at full resolution, cameras that move, turn, jump and age; the verifier.
wxl_add_unit_test(wxl-modern-scene-occlusion-test SOURCES OcclusionTest.cpp LINK wxl-modern-scene-core)
wxl_add_unit_test(wxl-modern-scene-verify-test SOURCES VerifyTest.cpp LINK wxl-modern-scene-core)
# The scene takes the occluders' depth itself: the camera made from the client's view, the plan of a frame's snapshot (demand,
# once a frame, the boxes named through Exclude), the Exclude member's slot and wrapper, and the horizon budget members of
# wxl.scene (table, wrapper, a table older than they are). The wrappers include the SDK's service header, which includes
# windows.h.
wxl_add_unit_test(wxl-modern-scene-capture-test SOURCES CaptureTest.cpp LINK wxl-modern-scene-core)
target_compile_definitions(wxl-modern-scene-capture-test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

# The scene depth helper of the SDK (wxl/d3d9/SceneDepth.hpp, WorldDepth.hpp): the depth's sampler, what is given back
# and the client's cached sampler states marked, when the depth can be read, and the world's depth range, on a recording
# stand-in for the device and a made-up wxl.scene table (no device, no client).
wxl_add_unit_test(wxl-modern-scene-scene-depth-test SOURCES SceneDepthTest.cpp LINK wxl-modern-scene-core)
target_compile_definitions(wxl-modern-scene-scene-depth-test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

# The programs are the ones the DLL embeds (the colour grading's included), compiled at run time: a compile that fails
# fails the test (skipped, code 77, without d3dcompiler_47.dll), and this checks their version tokens.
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

# The light feed (src/light): the retail lighting state written as the client's CurrentLight, the fog in the client's
# terms, the zone light blends and where a light record comes from, on made-up states and tables (no client, no data).
wxl_add_unit_test(wxl-modern-scene-light-bands-test SOURCES LightBandsTest.cpp LINK wxl-modern-scene-light)
wxl_add_unit_test(wxl-modern-scene-light-fog-test SOURCES LightFogTest.cpp LINK wxl-modern-scene-light)
wxl_add_unit_test(wxl-modern-scene-light-zones-test SOURCES LightZonesTest.cpp LINK wxl-modern-scene-light)
wxl_add_unit_test(wxl-modern-scene-light-origin-test SOURCES LightOriginTest.cpp LINK wxl-modern-scene-light)

# The client's functions the feed follows, beside the client image itself: addresses, stack arguments, the caller's cleanup
# and every offset of CurrentLight, LightRec and LightParamsRec it writes or reads. Skipped (code 77) without the image,
# whose path is $WXL_WOW_EXE (no default) or the test's first argument.
wxl_add_stock_test(wxl-modern-scene-light-stock-test SOURCES LightStockTest.cpp LINK wxl-modern-scene-light)
set_tests_properties(wxl-modern-scene-light-stock-test PROPERTIES SKIP_RETURN_CODE 77)

# The bands and zone lights against the retail tables themselves. Built with the wxl-db2 sources (WXL_DB2_SOURCE) and run
# with a folder holding DBFilesClient\ of the retail light tables (WXL_DB2_LIGHT_ROOT); neither has a default, and without
# either the test is skipped (code 77).
set(WXL_DB2_SOURCE "$ENV{WXL_DB2_SOURCE}" CACHE PATH "The wxl-db2 source folder, for the lighting test against the retail tables")
set(WXL_DB2_LIGHT_ROOT "$ENV{WXL_DB2_LIGHT_ROOT}" CACHE PATH "A folder holding DBFilesClient\\ of the retail light tables")
set(_light_retail_sources LightRetailTest.cpp)
set(_light_retail_include "")
set(_light_retail_db2 FALSE)
if(WXL_DB2_SOURCE AND EXISTS "${WXL_DB2_SOURCE}/src/schemas/light/LightStore.cpp")
    set(_light_retail_db2 TRUE)
    file(GLOB _light_retail_decode CONFIGURE_DEPENDS "${WXL_DB2_SOURCE}/src/decode/*.cpp")
    list(APPEND _light_retail_sources
         ${WXL_DB2_SOURCE}/src/schemas/light/LightTables.cpp ${WXL_DB2_SOURCE}/src/schemas/light/LightBlend.cpp
         ${WXL_DB2_SOURCE}/src/schemas/light/LightStore.cpp ${_light_retail_decode}
         ${WXL_DB2_SOURCE}/src/table/Db2Table.cpp ${WXL_DB2_SOURCE}/src/table/Db2TableFile.cpp
         ${WXL_DB2_SOURCE}/src/table/TableLocale.cpp ${WXL_DB2_SOURCE}/src/catalog/Catalog.cpp
         ${WXL_DB2_SOURCE}/src/catalog/Prefetched.cpp
         ${WXL_DB2_SOURCE}/src/io/ClientFile.cpp)
    set(_light_retail_include "${WXL_DB2_SOURCE}/src")
endif()
wxl_add_unit_test(wxl-modern-scene-light-retail-test SOURCES ${_light_retail_sources}
                  INCLUDE ${_light_retail_include} LINK wxl-modern-scene-light)
if(_light_retail_db2)
    target_compile_definitions(wxl-modern-scene-light-retail-test PRIVATE WXL_LIGHT_DB2)
    target_link_libraries(wxl-modern-scene-light-retail-test PRIVATE WarcraftXL::game)
endif()
set_tests_properties(wxl-modern-scene-light-retail-test PROPERTIES SKIP_RETURN_CODE 77
                     ENVIRONMENT "WXL_DB2_LIGHT_ROOT=${WXL_DB2_LIGHT_ROOT}")

# The fog state (src/fog): the fog record a light state makes against numbers worked out from the retail programs, the opaque
# distance, the ramp row and its bounds, the light state held at the camera, the view's end, and the fog styles, on made-up
# states (no client, no data).
wxl_add_unit_test(wxl-modern-scene-fog-record-test SOURCES FogRecordTest.cpp LINK wxl-modern-scene-fog)
wxl_add_unit_test(wxl-modern-scene-fog-state-test SOURCES FogStateTest.cpp LINK wxl-modern-scene-fog)
wxl_add_unit_test(wxl-modern-scene-fog-styles-test SOURCES FogStylesTest.cpp LINK wxl-modern-scene-fog)
# The fog record's edge cases: no density, the camera inside the fog, a point at the camera, the sun fog off, the far clip.
wxl_add_unit_test(wxl-modern-scene-fog-model-edge-test SOURCES FogModelEdgeTest.cpp LINK wxl-modern-scene-fog)

# A fog_styles.json of the game against the reader: the file named by WXL_FOG_STYLES_FILE (no default). Without it the test is
# skipped (code 77).
set(WXL_FOG_STYLES_FILE "$ENV{WXL_FOG_STYLES_FILE}" CACHE FILEPATH "A fog_styles.json, for the fog styles test against a real file")
wxl_add_unit_test(wxl-modern-scene-fog-styles-file-test SOURCES FogStylesFileTest.cpp LINK wxl-modern-scene-fog)
set_tests_properties(wxl-modern-scene-fog-styles-file-test PROPERTIES SKIP_RETURN_CODE 77
                     ENVIRONMENT "WXL_FOG_STYLES_FILE=${WXL_FOG_STYLES_FILE}")

# The map lights (src/maplight): the light file reader, the client's point light terms, the rules, the flicker, which lights a draw
# is offered, the rows a vertex program reads and a spot light's cone, on made-up files (no client, no data). With
# WXL_MAP_LIGHTS in the environment (light file paths, ';' between) each real file too: read whole, its tiles against its
# positions, every light given usable terms; without it that part is skipped.
wxl_add_unit_test(wxl-modern-scene-maplight-test SOURCES MapLightsTest.cpp LINK wxl-modern-scene-maplight)
# The answers kept from one frame to the next (Kept.hpp) against the same answers worked out again.
wxl_add_unit_test(wxl-modern-scene-maplight-kept-test SOURCES MapLightKeptTest.cpp LINK wxl-modern-scene-maplight)
# The wxl.maplight contract on made-up maps: every query of the table and of its C++ wrapper, the colour scale, the stamps, the
# answers kept for a chunk. The wrapper includes the SDK's service header, which includes windows.h.
wxl_add_unit_test(wxl-modern-scene-maplight-service-test SOURCES MapLightServiceTest.cpp LINK wxl-modern-scene-maplight)
target_compile_definitions(wxl-modern-scene-maplight-service-test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
# A draw's places filled again by the lights' choice, the kept choices, the draw's counts and the probe.
wxl_add_unit_test(wxl-modern-scene-maplight-draw-test SOURCES MapLightDrawTest.cpp LINK wxl-modern-scene-maplight)

# The passes that act on the whole image (src/post): the colour grading's arithmetic (strip sampling, weights, table
# selection, fading, BLP header) on made-up tables, and the native sun shafts' parameter block and pass flags (no client,
# no renderer).
wxl_add_unit_test(wxl-modern-scene-color-grade-test SOURCES ColorGradeTest.cpp LINK wxl-modern-scene-post)
wxl_add_unit_test(wxl-modern-scene-sun-shafts-test SOURCES SunShaftsTest.cpp INCLUDE "${PROJECT_SOURCE_DIR}/src")

# A retail colour grading lookup file against the reader: the BLP named by WXL_GRADE_BLP (no default). Without it the test is
# skipped (code 77).
set(WXL_GRADE_BLP "$ENV{WXL_GRADE_BLP}" CACHE FILEPATH "A retail colour grading lookup BLP, for the colour grading test against a real file")
wxl_add_unit_test(wxl-modern-scene-color-grade-file-test SOURCES ColorGradeFileTest.cpp LINK wxl-modern-scene-post)
set_tests_properties(wxl-modern-scene-color-grade-file-test PROPERTIES SKIP_RETURN_CODE 77
                     ENVIRONMENT "WXL_GRADE_BLP=${WXL_GRADE_BLP}")
