// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading's lookup tables (see GradePass.hpp): up to four kept, each file read once through the client's
// archives (named by wxl.fdid, else fdid\<id>.blp) and checked, made on demand as a Direct3D 9 texture or as a texture
// the client makes for a renderer of the GX stream. The least recently used table gives way to a new one.

#pragma once

#include "post/ColorGrade.hpp"

#include <d3d9.h>

#include <cstdint>
#include <string>
#include <vector>

namespace scene::post::grade
{
    template <class T>
    void Release(T*& p)
    {
        if (p)
            p->Release();
        p = nullptr;
    }

    /// One lookup table: the file kept (a Reset makes the texture again from it), the texture once made.
    struct Lut
    {
        uint32_t fdid = 0;
        bool failed = false;
        std::vector<uint8_t> file;
        Blp blp;
        IDirect3DTexture9* texture = nullptr;
        std::string name;      ///< the file's name, for the log
        void* gx = nullptr;    ///< CGxTex* of the native pass (GxTexCreate), whose texels are this file's level 0
        bool gxFailed = false; ///< GxTexCreate refused it: not tried again
        uint32_t stamp = 0;
    };

    /// The table of `fdid` ready to draw on `device` (its texture made there), else null.
    Lut* Acquire(IDirect3DDevice9* device, uint32_t fdid);

    /// The table of `fdid` as a texture the client made (for the native pass), else null. GxTexCreate takes sides that are
    /// powers of two only: a strip of N = 16, 32 or 64 (every retail one is 32).
    Lut* AcquireGx(uint32_t fdid);

    /// Releases every table's Direct3D 9 texture (default pool); the files stay.
    void ReleaseTextures();

    /// How many tables have a Direct3D 9 texture now.
    uint32_t TexturesAlive();
}
