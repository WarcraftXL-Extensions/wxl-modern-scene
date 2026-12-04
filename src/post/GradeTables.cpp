// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading's lookup tables (see GradeTables.hpp).

#include "post/GradeTables.hpp"

#include <wxl/Fdid.hpp>
#include <wxl/Log.hpp>
#include <wxl/offsets/free/G.hpp>
#include <wxl/offsets/free/S.hpp>

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace scene::post::grade
{
    namespace
    {
        namespace off = ::wxl::offsets;

        /// The longest file name a table is read by (wxl.fdid's path, or fdid\<id>.blp).
        constexpr size_t kNameSize = MAX_PATH;

        // The client's GX textures (cdecl).
        /// EGxTexFormat: GxTex_Argb8888 = D3DFMT_A8R8G8B8 (B,G,R,A bytes), GxTex_Dxt1.
        constexpr uint32_t kGxTexArgb8888 = 2, kGxTexDxt1 = 6;
        /// CGxTexFlags as CGxTexFlags(GxTex_Linear, 0, 0, 0, 0, 0, 1) writes it: m_filter
        /// (bits 0-2) GxTex_Linear 1, no wrap, no mips, m_maxAnisotropy (bits 9-13) 1. The renderer samples the tables with
        /// the pass's own sampler (linear clamp) anyway.
        constexpr uint32_t kGxTexFlagsLinear = 0x1u | (1u << 9);
        /// EGxTexCommand GxTex_Latch: the callback hands over a level's texels.
        constexpr uint32_t kGxTexLatch = 1;

        /// GxTexCreate(width, height, EGxTexFormat, CGxTexFlags by value, userArg, userFunc, CGxTex*& out): a 2D texture of
        /// sides powers of two, 8 or more (0 and SErrSetLastError(0x57) otherwise).
        using GxTexCreateFn = int32_t(__cdecl*)(uint32_t width, uint32_t height, uint32_t format, uint32_t flags, void* userArg,
                                                void* userFunc, void** out);
        /// GxTexDestroy(CGxTex*): g_theGxDevicePtr->TexDestroy.
        using GxTexDestroyFn = void(__cdecl*)(void* texture);

        constexpr size_t kMaxLuts = 4;

        Lut g_luts[kMaxLuts];
        uint32_t g_frame = 0;

        /// The table's file name: the path wxl.fdid gives, else fdid\<id>.blp.
        void NameOf(uint32_t fdid, char (&name)[kNameSize])
        {
            static const wxl::Service<wxl::Fdid> fdids;
            if (const wxl::Fdid* service = fdids.Get())
            {
                service->NameOr(fdid, "blp", name);
                return;
            }
            std::snprintf(name, sizeof name, "fdid\\%u.blp", static_cast<unsigned>(fdid));
        }

        bool ReadFile(uint32_t fdid, std::vector<uint8_t>& out, char (&name)[kNameSize])
        {
            NameOf(fdid, name);
            void* file = nullptr;
            if (!reinterpret_cast<int32_t(__stdcall*)(const char*, void**)>(off::SFileOpenFile)(name, &file) || !file)
                return false;
            const uint32_t size = reinterpret_cast<uint32_t(__stdcall*)(void*, uint32_t*)>(off::SFileGetFileSize)(file, nullptr);
            bool ok = size >= 148 && size <= (4u << 20);
            if (ok)
            {
                out.resize(size);
                uint32_t read = 0;
                ok = reinterpret_cast<off::SFileReadFileFn>(off::SFileReadFile)(file, out.data(), size, &read, nullptr, 0) && read == size;
            }
            reinterpret_cast<int32_t(__stdcall*)(void*)>(off::SFileCloseFile)(file);
            return ok;
        }

        /// The texture of a table's level 0: a system copy filled, then updated into a default-pool texture.
        bool MakeTexture(IDirect3DDevice9* device, Lut& lut)
        {
            const D3DFORMAT format = lut.blp.dxt1 ? D3DFMT_DXT1 : D3DFMT_A8R8G8B8;
            IDirect3DTexture9* staging = nullptr;
            IDirect3DTexture9* texture = nullptr;
            bool ok = SUCCEEDED(device->CreateTexture(lut.blp.width, lut.blp.height, 1, 0, format, D3DPOOL_SYSTEMMEM, &staging, nullptr));
            if (ok)
            {
                D3DLOCKED_RECT locked{};
                ok = SUCCEEDED(staging->LockRect(0, &locked, nullptr, 0));
                if (ok)
                {
                    const uint32_t rows = lut.blp.dxt1 ? lut.blp.height / 4 : lut.blp.height;
                    const size_t rowBytes = lut.blp.bytes / rows;
                    for (uint32_t y = 0; y < rows; ++y)
                        std::memcpy(static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch, lut.blp.data + y * rowBytes, rowBytes);
                    staging->UnlockRect(0);
                }
            }
            ok = ok && SUCCEEDED(device->CreateTexture(lut.blp.width, lut.blp.height, 1, 0, format, D3DPOOL_DEFAULT, &texture, nullptr));
            ok = ok && SUCCEEDED(device->UpdateTexture(staging, texture));
            Release(staging);
            if (!ok)
                Release(texture);
            lut.texture = texture;
            return ok;
        }

        void DestroyGx(Lut& lut)
        {
            // The client frees every texture itself when its device goes (g_theGxDevicePtr cleared then): nothing to give back.
            if (lut.gx && *reinterpret_cast<void* const*>(off::g_theGxDevicePtr))
                reinterpret_cast<GxTexDestroyFn>(off::GxTexDestroy)(lut.gx);
            lut.gx = nullptr;
        }

        /// The slot of `fdid` with its file read and checked, else null (a file that is absent or not a strip is told once and
        /// not tried again). The least recently used slot is given up for a new table, with its textures.
        Lut* Load(uint32_t fdid)
        {
            if (!fdid)
                return nullptr;
            Lut* slot = nullptr;
            for (Lut& lut : g_luts)
                if (lut.fdid == fdid)
                    slot = &lut;
            if (!slot)
            {
                slot = &g_luts[0];
                for (Lut& lut : g_luts)
                    if (lut.stamp < slot->stamp)
                        slot = &lut;
                Release(slot->texture);
                DestroyGx(*slot);
                *slot = Lut{};
                slot->fdid = fdid;
                char name[kNameSize];
                if (!ReadFile(fdid, slot->file, name))
                {
                    slot->failed = true;
                    wxl::Log::Warn("color grading: lookup table {} not found ({})", fdid, name);
                }
                else if (!ParseBlp(slot->file.data(), slot->file.size(), slot->blp))
                {
                    slot->failed = true;
                    wxl::Log::Warn("color grading: {} ({}) is not a lookup strip (BLP2, N*N x N, uncompressed or DXT1)", name, fdid);
                }
                else
                {
                    slot->name = name;
                    wxl::Log::Info("color grading: lookup table {} = {} ({}x{}, {}) read", fdid, name, slot->blp.width,
                                   slot->blp.height, slot->blp.dxt1 ? "DXT1" : "BGRA");
                }
            }
            slot->stamp = ++g_frame;
            return slot->failed ? nullptr : slot;
        }

        /// The table's GxTexUserFunc (the shape of EmblemTextureUpdate 0x00599160): level 0 of the file, its rows as they lie
        /// (B,G,R,A bytes, or DXT1 blocks: 8 bytes a block of 4x4, as CCharacterComponent::UpdateBaseTexture 0x004EFDF0 gives
        /// the stride of one).
        void __cdecl LutTexels(uint32_t command, uint32_t width, uint32_t, uint32_t, uint32_t, void* userArg, uint32_t& stride,
                               const void*& texels)
        {
            if (command != kGxTexLatch || !userArg)
                return;
            const Lut& lut = *static_cast<const Lut*>(userArg);
            stride = lut.blp.dxt1 ? (width / 4) * 8 : width * 4;
            texels = lut.blp.data;
        }
    }

    Lut* Acquire(IDirect3DDevice9* device, uint32_t fdid)
    {
        Lut* slot = Load(fdid);
        if (!slot)
            return nullptr;
        if (!slot->texture && !MakeTexture(device, *slot))
        {
            slot->failed = true;
            wxl::Log::Warn("color grading: lookup table {} could not be made as a texture", fdid);
            return nullptr;
        }
        return slot;
    }

    Lut* AcquireGx(uint32_t fdid)
    {
        Lut* slot = Load(fdid);
        if (!slot || slot->gxFailed)
            return nullptr;
        if (!slot->gx)
        {
            void* texture = nullptr;
            const uint32_t format = slot->blp.dxt1 ? kGxTexDxt1 : kGxTexArgb8888;
            const int32_t made = reinterpret_cast<GxTexCreateFn>(off::GxTexCreate)(slot->blp.width, slot->blp.height, format,
                                                                                  kGxTexFlagsLinear, slot,
                                                                                  reinterpret_cast<void*>(&LutTexels), &texture);
            if (!made || !texture)
            {
                slot->gxFailed = true;
                wxl::Log::Warn("color grading: lookup table {} ({}x{}) could not be made as a GX texture (GxTexCreate refused it)", fdid,
                               slot->blp.width, slot->blp.height);
                return nullptr;
            }
            slot->gx = texture;
        }
        return slot;
    }

    void ReleaseTextures()
    {
        for (Lut& lut : g_luts)
            Release(lut.texture);
    }

    uint32_t TexturesAlive()
    {
        uint32_t tables = 0;
        for (const Lut& lut : g_luts)
            tables += lut.texture ? 1u : 0u;
        return tables;
    }
}
