// SPDX-License-Identifier: GPL-3.0-or-later

#include "gpu/OcclusionGpu.hpp"

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cstring>

// The programs, compiled by fxc at build time from programs/*.hlsl (shader model 3.0).
#include "Fullscreen.vs.h"
#include "OcclusionBlocks.ps.h"
#include "OcclusionBox.vs.h"
#include "OcclusionBox.ps.h"

namespace scene
{
    namespace
    {
        template <class T>
        void Release(T*& object)
        {
            if (object)
            {
                object->Release();
                object = nullptr;
            }
        }

        struct QuadVertex
        {
            float x, y, u, v;
        };

        constexpr QuadVertex kQuad[4] = {
            { -1.0f, 1.0f, 0.0f, 0.0f },
            { 1.0f, 1.0f, 1.0f, 0.0f },
            { -1.0f, -1.0f, 0.0f, 1.0f },
            { 1.0f, -1.0f, 1.0f, 1.0f },
        };

        // The twelve triangles and the twelve edges of a box whose corner k is (k & 1 ? max : min, k & 2 ..., k & 4 ...).
        constexpr uint16_t kFaces[36] = { 0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                          2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3 };
        constexpr uint16_t kEdges[24] = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7 };

        uint64_t Ticks()
        {
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            return static_cast<uint64_t>(t.QuadPart);
        }

        float Microseconds(uint64_t ticks)
        {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            return f.QuadPart ? static_cast<float>(static_cast<double>(ticks) * 1e6 / static_cast<double>(f.QuadPart)) : 0.0f;
        }

        /// Everything a pass of ours needs set, whatever the client left. The state block puts it all back.
        void SetCommonState(IDirect3DDevice9* device)
        {
            device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
            device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
            device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            device->SetRenderState(D3DRS_FOGENABLE, FALSE);
            device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
            device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
            device->SetRenderState(D3DRS_DEPTHBIAS, 0);
            device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
        }

        /// The eye-relative world-to-clip matrix as four float rows (the program reads it row-major).
        void Rows(const occlusion::Mat4& worldToClip, const double eye[3], float out[16])
        {
            // clip = (p - eye + eye) * M: the translation row takes eye * M on top.
            const double* m = worldToClip.m;
            for (int c = 0; c < 4; ++c)
            {
                out[c]      = static_cast<float>(m[c]);
                out[4 + c]  = static_cast<float>(m[4 + c]);
                out[8 + c]  = static_cast<float>(m[8 + c]);
                out[12 + c] = static_cast<float>(eye[0] * m[c] + eye[1] * m[4 + c] + eye[2] * m[8 + c] + m[12 + c]);
            }
        }

        void Corners(const float mn[3], const float mx[3], const double eye[3], float out[24])
        {
            for (int k = 0; k < 8; ++k)
            {
                out[k * 3 + 0] = static_cast<float>(((k & 1) ? mx[0] : mn[0]) - eye[0]);
                out[k * 3 + 1] = static_cast<float>(((k & 2) ? mx[1] : mn[1]) - eye[1]);
                out[k * 3 + 2] = static_cast<float>(((k & 4) ? mx[2] : mn[2]) - eye[2]);
            }
        }
    }

    OcclusionGpu::~OcclusionGpu()
    {
        ReleaseAll();
    }

    bool OcclusionGpu::Probe(IDirect3DDevice9* device, const char*& why)
    {
        why = nullptr;
        if (!device) return false;
        if (m_device != device)
        {
            ReleaseAll();
            m_device = device;
            m_probed = false;
        }
        if (m_probed)
        {
            why = m_supported ? nullptr : "the device lacks what the occlusion needs";
            return m_supported;
        }
        m_probed    = true;
        m_supported = false;
        IDirect3D9* d3d = nullptr;
        if (FAILED(device->GetDirect3D(&d3d)) || !d3d)
        {
            why = "no Direct3D object";
            return false;
        }
        D3DDEVICE_CREATION_PARAMETERS creation{};
        device->GetCreationParameters(&creation);
        D3DDISPLAYMODE mode{};
        d3d->GetAdapterDisplayMode(creation.AdapterOrdinal, &mode);
        const bool target = SUCCEEDED(d3d->CheckDeviceFormat(creation.AdapterOrdinal, creation.DeviceType, mode.Format,
                                                             D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE, D3DFMT_G32R32F));
        d3d->Release();
        const bool events     = SUCCEEDED(device->CreateQuery(D3DQUERYTYPE_EVENT, nullptr));
        const bool occlusion  = SUCCEEDED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, nullptr));
        m_timestamps          = SUCCEEDED(device->CreateQuery(D3DQUERYTYPE_TIMESTAMP, nullptr)) &&
                       SUCCEEDED(device->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, nullptr)) &&
                       SUCCEEDED(device->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, nullptr));
        if (!target) why = "no G32R32F render target";
        else if (!events) why = "no event query";
        else if (!occlusion) why = "no occlusion query";
        m_supported = target && events && occlusion;
        return m_supported;
    }

    bool OcclusionGpu::MakePrograms()
    {
        if (m_blocks && m_quadVertex && m_boxVertex && m_boxPixel && m_quadDeclaration && m_boxDeclaration) return true;
        if (m_programsFailed || !m_device) return false;
        const D3DVERTEXELEMENT9 quad[] = {
            { 0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
            { 0, 8, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
            D3DDECL_END(),
        };
        const D3DVERTEXELEMENT9 box[] = {
            { 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
            D3DDECL_END(),
        };
        const bool ok = SUCCEEDED(m_device->CreateVertexDeclaration(quad, &m_quadDeclaration)) &&
                        SUCCEEDED(m_device->CreateVertexDeclaration(box, &m_boxDeclaration)) &&
                        SUCCEEDED(m_device->CreateVertexShader(reinterpret_cast<const DWORD*>(g_vsFullscreen), &m_quadVertex)) &&
                        SUCCEEDED(m_device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_psOcclusionBlocks), &m_blocks)) &&
                        SUCCEEDED(m_device->CreateVertexShader(reinterpret_cast<const DWORD*>(g_vsOcclusionBox), &m_boxVertex)) &&
                        SUCCEEDED(m_device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_psOcclusionBox), &m_boxPixel));
        if (!ok)
        {
            Release(m_quadDeclaration);
            Release(m_boxDeclaration);
            Release(m_quadVertex);
            Release(m_blocks);
            Release(m_boxVertex);
            Release(m_boxPixel);
            m_programsFailed = true;
        }
        return ok;
    }

    bool OcclusionGpu::MakeBlock()
    {
        if (m_block) return true;
        // A block of every state (Capture saves them, Apply puts them back; the targets are put back by hand). Never a
        // recorded one: BeginStateBlock makes the runtime write the device's vtable back whole, taking out the core's
        // detours on Reset and Present (and with them OnDeviceLost).
        if (FAILED(m_device->CreateStateBlock(D3DSBT_ALL, &m_block)) || !m_block)
        {
            m_block = nullptr;
            return false;
        }
        return true;
    }

    bool OcclusionGpu::MakeTarget(uint32_t width, uint32_t height)
    {
        if (m_target && m_targetWidth == width && m_targetHeight == height) return true;
        Release(m_targetSurface);
        Release(m_target);
        for (Slot& slot : m_slots)
        {
            Release(slot.copy);
            slot.pending = false;
        }
        if (FAILED(m_device->CreateTexture(width, height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_G32R32F, D3DPOOL_DEFAULT, &m_target, nullptr)) || !m_target)
        {
            m_target = nullptr;
            return false;
        }
        if (FAILED(m_target->GetSurfaceLevel(0, &m_targetSurface)) || !m_targetSurface)
        {
            Release(m_target);
            return false;
        }
        m_targetWidth = width, m_targetHeight = height;
        return true;
    }

    int OcclusionGpu::Snapshot(IDirect3DTexture9* depth, uint32_t x0, uint32_t y0, uint32_t width, uint32_t height,
                               const Projection& projection, uint32_t& gridWidth, uint32_t& gridHeight)
    {
        if (!m_device || !m_supported || !depth || !width || !height || !projection.valid) return -1;
        if (!MakePrograms()) return -1;
        gridWidth  = (width + kBlock - 1) / kBlock;
        gridHeight = (height + kBlock - 1) / kBlock;
        int slot = -1;
        for (uint32_t k = 0; k < kSlots; ++k)
            if (!m_slots[k].pending)
            {
                slot = static_cast<int>(k);
                break;
            }
        if (slot < 0) return -1;
        if (!MakeTarget(gridWidth, gridHeight)) return -1;
        Slot& s = m_slots[slot];
        if (!s.copy &&
            (FAILED(m_device->CreateOffscreenPlainSurface(gridWidth, gridHeight, D3DFMT_G32R32F, D3DPOOL_SYSTEMMEM, &s.copy, nullptr)) || !s.copy))
        {
            s.copy = nullptr;
            return -1;
        }
        if (!s.event && (FAILED(m_device->CreateQuery(D3DQUERYTYPE_EVENT, &s.event)) || !s.event))
        {
            s.event = nullptr;
            return -1;
        }
        if (!MakeBlock()) return -1;
        if (FAILED(m_block->Capture())) return -1;

        D3DSURFACE_DESC depthDesc{};
        depth->GetLevelDesc(0, &depthDesc);
        IDirect3DSurface9* savedTarget = nullptr;
        IDirect3DSurface9* savedDepth  = nullptr;
        m_device->GetRenderTarget(0, &savedTarget);
        m_device->GetDepthStencilSurface(&savedDepth);

        // No depth buffer bound while the INTZ one is read as a texture.
        m_device->SetRenderTarget(0, m_targetSurface);
        m_device->SetDepthStencilSurface(nullptr);
        const D3DVIEWPORT9 viewport{ 0, 0, gridWidth, gridHeight, 0.0f, 1.0f };
        m_device->SetViewport(&viewport);
        SetCommonState(m_device);
        m_device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
        m_device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        m_device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
        m_device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        m_device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        m_device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        m_device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        m_device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        m_device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);

        const float halfPixel[4] = { 1.0f / static_cast<float>(gridWidth), 1.0f / static_cast<float>(gridHeight), 0.0f, 0.0f };
        const float texel[4]     = { 1.0f / static_cast<float>(depthDesc.Width), 1.0f / static_cast<float>(depthDesc.Height),
                                     static_cast<float>(x0), static_cast<float>(y0) };
        const float range[4]     = { projection.zMin, 1.0f / (projection.zMax - projection.zMin), projection.a, projection.b };
        const float size[4]      = { static_cast<float>(width - 1), static_cast<float>(height - 1), 0.0f, 0.0f };
        const float plane[4]     = { occlusion::kPlaneAbsolute, occlusion::kPlaneRelative, 0.0f, 0.0f };
        m_device->SetVertexDeclaration(m_quadDeclaration);
        m_device->SetVertexShader(m_quadVertex);
        m_device->SetPixelShader(m_blocks);
        m_device->SetVertexShaderConstantF(0, halfPixel, 1);
        m_device->SetPixelShaderConstantF(0, texel, 1);
        m_device->SetPixelShaderConstantF(1, range, 1);
        m_device->SetPixelShaderConstantF(2, size, 1);
        m_device->SetPixelShaderConstantF(3, plane, 1);
        m_device->SetTexture(0, depth);
        const HRESULT drawn = m_device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, kQuad, sizeof(QuadVertex));
        m_device->SetTexture(0, nullptr);
        m_device->SetRenderTarget(0, savedTarget);
        m_device->SetDepthStencilSurface(savedDepth);
        m_block->Apply();
        Release(savedTarget);
        Release(savedDepth);
        if (FAILED(drawn)) return -1;

        // The copy is ordered, not waited for: the surface is read once the event after it is done.
        const uint64_t t0     = Ticks();
        const HRESULT  copied = m_device->GetRenderTargetData(m_targetSurface, s.copy);
        m_copyMicroseconds    = Microseconds(Ticks() - t0);
        m_copyWorst           = std::max(m_copyWorst, m_copyMicroseconds);
        if (FAILED(copied)) return -1;
        s.event->Issue(D3DISSUE_END);
        s.pending = true;
        s.width = gridWidth, s.height = gridHeight;
        return slot;
    }

    bool OcclusionGpu::Done(int slot)
    {
        if (slot < 0 || slot >= static_cast<int>(kSlots)) return false;
        Slot& s = m_slots[slot];
        if (!s.pending || !s.event) return false;
        BOOL done = FALSE;
        return s.event->GetData(&done, sizeof done, 0) == S_OK;
    }

    bool OcclusionGpu::Read(int slot, std::vector<float>& nearZ, std::vector<float>& farZ)
    {
        if (slot < 0 || slot >= static_cast<int>(kSlots)) return false;
        Slot& s = m_slots[slot];
        if (!s.pending || !s.copy) return false;
        D3DLOCKED_RECT locked{};
        const HRESULT hr = s.copy->LockRect(&locked, nullptr, D3DLOCK_READONLY | D3DLOCK_DONOTWAIT);
        if (hr == D3DERR_WASSTILLDRAWING) return false;
        s.pending = false;
        if (FAILED(hr)) return false;
        nearZ.resize(static_cast<size_t>(s.width) * s.height);
        farZ.resize(nearZ.size());
        for (uint32_t y = 0; y < s.height; ++y)
        {
            const float* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch);
            for (uint32_t x = 0; x < s.width; ++x)
            {
                nearZ[static_cast<size_t>(y) * s.width + x] = row[x * 2 + 0];
                farZ[static_cast<size_t>(y) * s.width + x]  = row[x * 2 + 1];
            }
        }
        s.copy->UnlockRect();
        return true;
    }

    void OcclusionGpu::Free(int slot)
    {
        if (slot >= 0 && slot < static_cast<int>(kSlots)) m_slots[slot].pending = false;
    }

    uint32_t OcclusionGpu::Pending() const
    {
        uint32_t n = 0;
        for (const Slot& s : m_slots) n += s.pending;
        return n;
    }

    void OcclusionGpu::SetBoxState(const occlusion::Mat4& worldToClip, const double eye[3], bool queries)
    {
        SetCommonState(m_device);
        if (queries)
        {
            // Against the depth that is bound, nothing written.
            m_device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
            m_device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
            m_device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
        }
        else
        {
            m_device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
            m_device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
        }
        m_device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        float rows[16];
        Rows(worldToClip, eye, rows);
        m_device->SetVertexDeclaration(m_boxDeclaration);
        m_device->SetVertexShader(m_boxVertex);
        m_device->SetPixelShader(m_boxPixel);
        m_device->SetVertexShaderConstantF(0, rows, 4);
        const float white[4] = { 1, 1, 1, 1 };
        m_device->SetPixelShaderConstantF(0, white, 1);
        m_eye[0] = eye[0], m_eye[1] = eye[1], m_eye[2] = eye[2];
    }

    bool OcclusionGpu::OpenQueries(const occlusion::Mat4& worldToClip, const double eye[3])
    {
        if (!m_device || !m_supported || !MakePrograms()) return false;
        if (!MakeBlock()) return false;
        if (FAILED(m_block->Capture())) return false;
        SetBoxState(worldToClip, eye, true);
        m_queriesOpen = true;
        return true;
    }

    void OcclusionGpu::CloseQueries()
    {
        if (!m_queriesOpen) return;
        m_queriesOpen = false;
        m_block->Apply();
    }

    bool OcclusionGpu::Begin(uint32_t& handle)
    {
        if (!m_queriesOpen) return false;
        for (uint32_t k = 0; k < kQueries; ++k)
        {
            if (m_queryBusy[k]) continue;
            if (!m_queries[k] && (FAILED(m_device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &m_queries[k])) || !m_queries[k]))
            {
                m_queries[k] = nullptr;
                return false;
            }
            m_queries[k]->Issue(D3DISSUE_BEGIN);
            m_queryBusy[k] = true;
            handle         = k;
            return true;
        }
        return false;
    }

    void OcclusionGpu::Draw(const float boxMin[3], const float boxMax[3])
    {
        float corners[24];
        Corners(boxMin, boxMax, m_eye, corners);
        m_device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 8, 12, kFaces, D3DFMT_INDEX16, corners, sizeof(float) * 3);
    }

    void OcclusionGpu::End(uint32_t handle)
    {
        if (handle < kQueries && m_queries[handle]) m_queries[handle]->Issue(D3DISSUE_END);
    }

    int OcclusionGpu::Read(uint32_t handle, uint32_t& pixels)
    {
        if (handle >= kQueries || !m_queries[handle] || !m_queryBusy[handle]) return -1;
        DWORD visible = 0;
        const HRESULT hr = m_queries[handle]->GetData(&visible, sizeof visible, 0);
        if (hr == S_FALSE) return 0;
        m_queryBusy[handle] = false;
        if (FAILED(hr)) return -1;
        pixels = visible;
        return 1;
    }

    void OcclusionGpu::Drop(uint32_t handle)
    {
        if (handle < kQueries) m_queryBusy[handle] = false;
    }

    void OcclusionGpu::DrawBoxes(const std::vector<DebugBox>& boxes, const occlusion::Mat4& worldToClip, const double eye[3])
    {
        if (boxes.empty() || !m_device || !m_supported || !MakePrograms()) return;
        if (!MakeBlock()) return;
        if (FAILED(m_block->Capture())) return;
        SetBoxState(worldToClip, eye, false);
        for (const DebugBox& b : boxes)
        {
            const float colour[4] = { ((b.argb >> 16) & 0xFF) / 255.0f, ((b.argb >> 8) & 0xFF) / 255.0f, (b.argb & 0xFF) / 255.0f, 1.0f };
            m_device->SetPixelShaderConstantF(0, colour, 1);
            float corners[24];
            Corners(b.min, b.max, eye, corners);
            m_device->DrawIndexedPrimitiveUP(D3DPT_LINELIST, 0, 8, 12, kEdges, D3DFMT_INDEX16, corners, sizeof(float) * 3);
        }
        m_block->Apply();
    }

    void OcclusionGpu::TimerBegin(uint32_t slot)
    {
        if (slot >= kTimers || !m_device || !m_timestamps) return;
        Timer& t = m_timers[slot][m_timerNext[slot]];
        if (t.state != 0) return; // the ring is full of readings not back yet: this frame is not timed
        if (!t.disjoint)
        {
            if (FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &t.disjoint)) ||
                FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &t.frequency)) ||
                FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &t.begin)) ||
                FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &t.end)))
            {
                Release(t.disjoint), Release(t.frequency), Release(t.begin), Release(t.end);
                m_timestamps = false;
                return;
            }
        }
        t.disjoint->Issue(D3DISSUE_BEGIN);
        t.begin->Issue(D3DISSUE_END);
        t.state = 1;
    }

    void OcclusionGpu::TimerEnd(uint32_t slot)
    {
        if (slot >= kTimers || !m_timestamps) return;
        Timer& t = m_timers[slot][m_timerNext[slot]];
        if (t.state != 1) return;
        t.end->Issue(D3DISSUE_END);
        t.frequency->Issue(D3DISSUE_END);
        t.disjoint->Issue(D3DISSUE_END);
        t.state            = 2;
        m_timerNext[slot]  = (m_timerNext[slot] + 1) % kTimerRing;
    }

    void OcclusionGpu::PollTimers(double milliseconds[kTimers], uint32_t readings[kTimers])
    {
        for (uint32_t slot = 0; slot < kTimers; ++slot)
            for (Timer& t : m_timers[slot])
            {
                if (t.state != 2) continue;
                BOOL    disjoint = TRUE;
                UINT64  frequency = 0, begin = 0, end = 0;
                if (t.disjoint->GetData(&disjoint, sizeof disjoint, 0) != S_OK) continue;
                if (t.frequency->GetData(&frequency, sizeof frequency, 0) != S_OK) continue;
                if (t.begin->GetData(&begin, sizeof begin, 0) != S_OK) continue;
                if (t.end->GetData(&end, sizeof end, 0) != S_OK) continue;
                t.state = 0;
                if (disjoint || !frequency || end < begin) continue;
                milliseconds[slot] += static_cast<double>(end - begin) * 1000.0 / static_cast<double>(frequency);
                ++readings[slot];
            }
    }

    void OcclusionGpu::ForgetDevice()
    {
        ReleaseAll();
        m_device = nullptr;
        m_probed = m_supported = false;
    }

    void OcclusionGpu::AbandonDevice()
    {
        m_targetSurface = nullptr, m_target = nullptr;
        m_targetWidth = m_targetHeight = 0;
        for (Slot& s : m_slots) s = Slot{};
        for (uint32_t k = 0; k < kQueries; ++k) m_queries[k] = nullptr, m_queryBusy[k] = false;
        for (auto& ring : m_timers)
            for (Timer& t : ring) t = Timer{};
        m_block = nullptr, m_quadDeclaration = nullptr, m_boxDeclaration = nullptr, m_quadVertex = nullptr;
        m_blocks = nullptr, m_boxVertex = nullptr, m_boxPixel = nullptr;
        m_queriesOpen = false;
        m_device = nullptr;
        m_probed = m_supported = false;
    }

    std::string OcclusionGpu::Alive() const
    {
        std::string out;
        const auto add = [&out](const char* what) {
            if (!out.empty()) out += ", ";
            out += what;
        };
        if (m_target || m_targetSurface) add("the block target");
        bool copies = false, events = false, queries = false, timers = false;
        for (const Slot& s : m_slots) copies |= s.copy != nullptr, events |= s.event != nullptr;
        for (uint32_t k = 0; k < kQueries; ++k) queries |= m_queries[k] != nullptr;
        for (const auto& ring : m_timers)
            for (const Timer& t : ring) timers |= t.disjoint || t.frequency || t.begin || t.end;
        if (copies) add("the system-memory copies");
        if (events) add("the event queries");
        if (queries) add("the occlusion queries");
        if (timers) add("the timestamp queries");
        if (m_block) add("the state block");
        if (m_quadDeclaration || m_boxDeclaration || m_quadVertex || m_blocks || m_boxVertex || m_boxPixel) add("the programs");
        return out.empty() ? std::string("nothing") : out;
    }

    void OcclusionGpu::ReleaseAll()
    {
        Release(m_targetSurface);
        Release(m_target);
        m_targetWidth = m_targetHeight = 0;
        for (Slot& s : m_slots)
        {
            Release(s.copy);
            Release(s.event);
            s.pending = false;
        }
        for (uint32_t k = 0; k < kQueries; ++k)
        {
            Release(m_queries[k]);
            m_queryBusy[k] = false;
        }
        for (auto& ring : m_timers)
            for (Timer& t : ring)
            {
                Release(t.disjoint), Release(t.frequency), Release(t.begin), Release(t.end);
                t.state = 0;
            }
        Release(m_block);
        Release(m_quadDeclaration);
        Release(m_boxDeclaration);
        Release(m_quadVertex);
        Release(m_blocks);
        Release(m_boxVertex);
        Release(m_boxPixel);
        m_programsFailed = false;
        m_queriesOpen    = false;
    }
}
