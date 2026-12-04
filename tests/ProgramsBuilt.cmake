# SPDX-License-Identifier: GPL-3.0-or-later
# The generated headers exist and hold a compiled program (a shader model 3 version token).
foreach(name Fullscreen.vs.h Normals.ps.h DebugDepth.ps.h DebugNormals.ps.h OcclusionBlocks.ps.h OcclusionBox.vs.h OcclusionBox.ps.h)
    if(NOT EXISTS "${DIR}/${name}")
        message(FATAL_ERROR "${name} was not generated")
    endif()
    file(READ "${DIR}/${name}" text)
    string(FIND "${text}" "const BYTE" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "${name} holds no byte array")
    endif()
    # fxc writes the bytes in decimal; a shader model 3 program starts with its version token, 0xFFFE0300 (vs_3_0) or
    # 0xFFFF0300 (ps_3_0), little-endian: 0, 3, 254 or 255, 255.
    string(REGEX MATCH "g_[A-Za-z]+\[\][ \n\r]*=[ \n\r]*\{[ \n\r]*0, *3, *25[45], *255" magic "${text}")
    if(NOT magic)
        message(FATAL_ERROR "${name} does not look like a compiled program")
    endif()
endforeach()
message(STATUS "programs: ok")
