// SPDX-License-Identifier: GPL-3.0-or-later

#include "gpu/SceneGpu.hpp"

#include <wxl/Log.hpp>

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cstdio>

// The programs, compiled by fxc at build time from programs/*.hlsl (shader model 3.0 for both stages).
#include "Fullscreen.vs.h"
#include "Normals.ps.h"
#include "DebugDepth.ps.h"
#include "DebugNormals.ps.h"

namespace scene
{
    namespace
    {
        constexpr D3DFORMAT kIntz = static_cast<D3DFORMAT>(MAKEFOURCC('I', 'N', 'T', 'Z'));

        template <class T>
        void Release(T*& object)
        {
            if (object)
            {
                object->Release();
                object = nullptr;
            }
        }

        struct Vertex
        {
            float x, y, u, v;
        };

        constexpr Vertex kQuad[4] = {
            { -1.0f, 1.0f, 0.0f, 0.0f },
            { 1.0f, 1.0f, 1.0f, 0.0f },
            { -1.0f, -1.0f, 0.0f, 1.0f },
            { 1.0f, -1.0f, 1.0f, 1.0f },
        };

        /// Everything a full-target pass of ours needs set, whatever the client left. The state block puts it all back.
        void SetPassState(IDirect3DDevice9* device)
        {
            device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
            device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
            device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            device->SetRenderState(D3DRS_FOGENABLE, FALSE);
            device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
            device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
            device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
            device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
            device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
            device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
            device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
        }
    }

    SceneGpu::~SceneGpu()
    {
        ReleaseAll();
        ReleaseDeviceObjects();
    }

    bool SceneGpu::Probe(IDirect3DDevice9* device, Capabilities& out)
    {
        out = Capabilities{};
        if (!device) return false;
        if (m_device != device)
        {
            // A new device (the backend was recreated): nothing of the old one is usable.
            ReleaseAll();
            ReleaseDeviceObjects();
            m_device = device; // not AddRef'd: the engine owns it, and every event hands it over again
        }

        IDirect3D9* d3d = nullptr;
        if (FAILED(device->GetDirect3D(&d3d)) || !d3d) return false;
        D3DDEVICE_CREATION_PARAMETERS creation{};
        device->GetCreationParameters(&creation);

        IDirect3DSurface9* target = nullptr;
        D3DSURFACE_DESC    desc{};
        if (SUCCEEDED(device->GetRenderTarget(0, &target)) && target)
        {
            target->GetDesc(&desc);
            target->Release();
        }
        out.samples = static_cast<uint32_t>(desc.MultiSampleType);
        out.width   = desc.Width;
        out.height  = desc.Height;

        D3DADAPTER_IDENTIFIER9 identifier{};
        if (SUCCEEDED(d3d->GetAdapterIdentifier(creation.AdapterOrdinal, 0, &identifier))) out.adapter = identifier.Description;

        D3DDISPLAYMODE mode{};
        d3d->GetAdapterDisplayMode(creation.AdapterOrdinal, &mode);

        const HRESULT format = d3d->CheckDeviceFormat(creation.AdapterOrdinal, creation.DeviceType, mode.Format,
                                                      D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, kIntz);
        const HRESULT match  = SUCCEEDED(format) ? d3d->CheckDepthStencilMatch(creation.AdapterOrdinal, creation.DeviceType,
                                                                               mode.Format, desc.Format ? desc.Format : mode.Format, kIntz)
                                                  : format;
        out.intz = SUCCEEDED(format) && SUCCEEDED(match);
        if (!out.intz)
        {
            char text[96];
            std::snprintf(text, sizeof text, "CheckDeviceFormat 0x%08lX, CheckDepthStencilMatch 0x%08lX",
                          static_cast<unsigned long>(format), static_cast<unsigned long>(match));
            out.detail = text;
        }

        m_normalsHalf = SUCCEEDED(d3d->CheckDeviceFormat(creation.AdapterOrdinal, creation.DeviceType, mode.Format,
                                                         D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE, D3DFMT_A16B16G16R16F));
        out.normalsHalf = m_normalsHalf;
        d3d->Release();
        m_probed = true;
        return true;
    }

    bool SceneGpu::ColorTarget(uint32_t& width, uint32_t& height, uint32_t& samples) const
    {
        width = height = samples = 0;
        if (!m_device) return false;
        IDirect3DSurface9* target = nullptr;
        if (FAILED(m_device->GetRenderTarget(0, &target)) || !target) return false;
        D3DSURFACE_DESC desc{};
        target->GetDesc(&desc);
        target->Release();
        width   = desc.Width;
        height  = desc.Height;
        samples = static_cast<uint32_t>(desc.MultiSampleType);
        return true;
    }

    bool SceneGpu::CreateDepth(uint32_t width, uint32_t height)
    {
        if (!m_device) return false;
        Release(m_depthSurface);
        Release(m_depth);
        const HRESULT hr = m_device->CreateTexture(width, height, 1, D3DUSAGE_DEPTHSTENCIL, kIntz, D3DPOOL_DEFAULT, &m_depth, nullptr);
        if (FAILED(hr) || !m_depth)
        {
            wxl::Log::Warn("INTZ {}x{} could not be created (0x{:08X})", width, height, static_cast<unsigned long>(hr));
            m_depth = nullptr;
            return false;
        }
        if (FAILED(m_depth->GetSurfaceLevel(0, &m_depthSurface)) || !m_depthSurface)
        {
            Release(m_depth);
            return false;
        }
        return true;
    }

    bool SceneGpu::CreateNormals(uint32_t width, uint32_t height)
    {
        if (!m_device) return false;
        Release(m_normalSurface);
        Release(m_normals);
        const D3DFORMAT format = m_normalsHalf ? D3DFMT_A16B16G16R16F : D3DFMT_A8R8G8B8;
        const HRESULT   hr     = m_device->CreateTexture(width, height, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, &m_normals, nullptr);
        if (FAILED(hr) || !m_normals)
        {
            wxl::Log::Warn("normal target {}x{} could not be created (0x{:08X})", width, height, static_cast<unsigned long>(hr));
            m_normals = nullptr;
            return false;
        }
        if (FAILED(m_normals->GetSurfaceLevel(0, &m_normalSurface)) || !m_normalSurface)
        {
            Release(m_normals);
            return false;
        }
        return true;
    }

    void SceneGpu::ReleaseAll()
    {
        UnbindDepth();
        Release(m_block); // a state block made before a Reset does not survive it
        Release(m_normalSurface);
        Release(m_normals);
        Release(m_depthSurface);
        Release(m_depth);
    }

    void SceneGpu::ForgetDevice()
    {
        ReleaseAll();
        ReleaseDeviceObjects();
        m_device = nullptr;
        m_probed = false;
    }

    void SceneGpu::AbandonDevice()
    {
        if (m_bound && m_slot && m_savedDepth && *m_slot == static_cast<void*>(m_depthSurface)) *m_slot = m_savedDepth;
        m_slot          = nullptr;
        m_bound         = false;
        m_savedDepth    = nullptr;
        m_depth         = nullptr;
        m_depthSurface  = nullptr;
        m_normals       = nullptr;
        m_normalSurface = nullptr;
        m_block         = nullptr;
        m_declaration   = nullptr;
        m_vertex        = nullptr;
        m_normalsShader = nullptr;
        m_debugDepth    = nullptr;
        m_debugNormals  = nullptr;
        m_device        = nullptr;
        m_probed        = false;
    }

    std::string SceneGpu::Alive() const
    {
        std::string out;
        const auto add = [&out](const char* what) {
            if (!out.empty()) out += ", ";
            out += what;
        };
        if (m_depth) add("the INTZ texture");
        if (m_normals) add("the normal target");
        if (m_block) add("the state block");
        if (m_savedDepth) add("a reference to the client's depth surface");
        if (m_bound) add("the INTZ surface bound");
        if (m_normalsShader || m_debugDepth || m_debugNormals || m_vertex || m_declaration) add("the programs");
        return out.empty() ? std::string("nothing") : out;
    }

    void SceneGpu::ReleaseDeviceObjects()
    {
        Release(m_block);
        Release(m_normalsShader);
        Release(m_debugDepth);
        Release(m_debugNormals);
        Release(m_vertex);
        Release(m_declaration);
        m_programsFailed = false;
    }

    bool SceneGpu::MakePrograms()
    {
        if (m_normalsShader && m_debugDepth && m_debugNormals && m_vertex && m_declaration) return true;
        if (m_programsFailed || !m_device) return false;
        const D3DVERTEXELEMENT9 elements[] = {
            { 0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
            { 0, 8, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
            D3DDECL_END(),
        };
        const bool ok = SUCCEEDED(m_device->CreateVertexDeclaration(elements, &m_declaration)) &&
                        SUCCEEDED(m_device->CreateVertexShader(reinterpret_cast<const DWORD*>(g_vsFullscreen), &m_vertex)) &&
                        SUCCEEDED(m_device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_psNormals), &m_normalsShader)) &&
                        SUCCEEDED(m_device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_psDebugDepth), &m_debugDepth)) &&
                        SUCCEEDED(m_device->CreatePixelShader(reinterpret_cast<const DWORD*>(g_psDebugNormals), &m_debugNormals));
        if (!ok)
        {
            wxl::Log::Warn("the full-screen programs could not be created: no normals, no debug view");
            ReleaseDeviceObjects();
            m_programsFailed = true;
        }
        return ok;
    }

    bool SceneGpu::BindDepth(void** clientSlot)
    {
        if (!m_device || !m_depthSurface) return false;
        IDirect3DSurface9* current = nullptr;
        m_device->GetDepthStencilSurface(&current);
        if (current == m_depthSurface)
        {
            Release(current);
            return true; // already ours (the pass was entered twice)
        }
        ReleaseSaved();
        m_savedDepth = current; // keeps the reference GetDepthStencilSurface took (may be null)

        // The depth buffer must be cleared the way the client clears its own: to the far plane, over the whole surface.
        D3DVIEWPORT9 viewport{};
        bool         changed = false;
        IDirect3DSurface9* target = nullptr;
        D3DSURFACE_DESC    desc{};
        if (SUCCEEDED(m_device->GetRenderTarget(0, &target)) && target)
        {
            target->GetDesc(&desc);
            target->Release();
        }
        const bool haveViewport = SUCCEEDED(m_device->GetViewport(&viewport));
        if (haveViewport && desc.Width && (viewport.X != 0 || viewport.Y != 0 || viewport.Width != desc.Width || viewport.Height != desc.Height))
        {
            D3DVIEWPORT9 full{ 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
            m_device->SetViewport(&full);
            changed = true;
        }
        m_device->SetDepthStencilSurface(m_depthSurface);
        m_device->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
        if (changed) m_device->SetViewport(&viewport);

        m_bound       = true;
        m_slot        = nullptr;
        m_slotPatched = false;
        if (clientSlot && m_savedDepth && *clientSlot == static_cast<void*>(m_savedDepth))
        {
            m_slot        = clientSlot;
            *m_slot       = m_depthSurface; // not AddRef'd: the engine's reference stays with the saved one
            m_slotPatched = true;
        }
        return true;
    }

    void SceneGpu::ReleaseSaved()
    {
        Release(m_savedDepth);
    }

    void SceneGpu::UnbindDepth()
    {
        if (!m_bound) return;
        m_bound = false;
        if (m_slot && m_savedDepth && *m_slot == static_cast<void*>(m_depthSurface)) *m_slot = m_savedDepth;
        m_slot = nullptr;
        if (m_device)
        {
            IDirect3DSurface9* current = nullptr;
            m_device->GetDepthStencilSurface(&current);
            // Only if ours is still the bound one: the engine may have moved on to a surface of its own.
            if (current == m_depthSurface) m_device->SetDepthStencilSurface(m_savedDepth);
            Release(current);
        }
        ReleaseSaved();
    }

    bool SceneGpu::DrawNormals(const Projection& projection, const Window& window)
    {
        if (!m_device || !m_depth || !m_normals || !m_normalSurface || !projection.valid) return false;
        if (!MakePrograms()) return false;
        if (!m_block && FAILED(m_device->CreateStateBlock(D3DSBT_ALL, &m_block))) return false;
        if (FAILED(m_block->Capture())) return false;

        D3DSURFACE_DESC depthDesc{}, normalDesc{};
        m_depth->GetLevelDesc(0, &depthDesc);
        m_normals->GetLevelDesc(0, &normalDesc);

        IDirect3DSurface9* savedTarget = nullptr;
        IDirect3DSurface9* savedDepth  = nullptr;
        m_device->GetRenderTarget(0, &savedTarget);
        m_device->GetDepthStencilSurface(&savedDepth);

        // No depth buffer bound while the INTZ one is read as a texture: nothing to hazard with.
        m_device->SetRenderTarget(0, m_normalSurface);
        m_device->SetDepthStencilSurface(nullptr);
        const D3DVIEWPORT9 viewport{ 0, 0, normalDesc.Width, normalDesc.Height, 0.0f, 1.0f };
        m_device->SetViewport(&viewport);
        SetPassState(m_device);

        const float spanU = window.u1 - window.u0;
        const float spanV = window.v1 - window.v0;
        const float halfPixel[4] = { 1.0f / static_cast<float>(normalDesc.Width), 1.0f / static_cast<float>(normalDesc.Height), 0.0f, 0.0f };
        const float texel[4]     = { 1.0f / static_cast<float>(depthDesc.Width), 1.0f / static_cast<float>(depthDesc.Height), 0.0f, 0.0f };
        const float proj[4]      = { projection.xScale, projection.yScale, projection.a, projection.b };
        const float range[4]     = { projection.zMin, 1.0f / (projection.zMax - projection.zMin), 0.0f, 0.0f };
        const float win[4]       = { window.u0, window.v0, spanU > 0.0f ? 1.0f / spanU : 1.0f, spanV > 0.0f ? 1.0f / spanV : 1.0f };

        m_device->SetVertexDeclaration(m_declaration);
        m_device->SetVertexShader(m_vertex);
        m_device->SetPixelShader(m_normalsShader);
        m_device->SetVertexShaderConstantF(0, halfPixel, 1);
        m_device->SetPixelShaderConstantF(0, texel, 1);
        m_device->SetPixelShaderConstantF(1, proj, 1);
        m_device->SetPixelShaderConstantF(2, range, 1);
        m_device->SetPixelShaderConstantF(3, win, 1);
        m_device->SetTexture(0, m_depth);
        const HRESULT drawn = m_device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, kQuad, sizeof(Vertex));

        m_device->SetTexture(0, nullptr);
        m_device->SetRenderTarget(0, savedTarget);
        m_device->SetDepthStencilSurface(savedDepth);
        m_block->Apply();
        Release(savedTarget);
        Release(savedDepth);
        return SUCCEEDED(drawn);
    }

    bool SceneGpu::DrawDebug(int kind, const Projection& projection, float range)
    {
        IDirect3DTexture9* source = kind == 0 ? m_depth : m_normals;
        if (!m_device || !source || !projection.valid) return false;
        if (!MakePrograms()) return false;
        if (!m_block && FAILED(m_device->CreateStateBlock(D3DSBT_ALL, &m_block))) return false;
        if (FAILED(m_block->Capture())) return false;

        IDirect3DSurface9* target = nullptr;
        D3DSURFACE_DESC    desc{};
        if (SUCCEEDED(m_device->GetRenderTarget(0, &target)) && target)
        {
            target->GetDesc(&desc);
            target->Release();
        }
        if (!desc.Width || !desc.Height) return false;

        const D3DVIEWPORT9 viewport{ 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
        m_device->SetViewport(&viewport);
        SetPassState(m_device);
        const float halfPixel[4] = { 1.0f / static_cast<float>(desc.Width), 1.0f / static_cast<float>(desc.Height), 0.0f, 0.0f };
        const float depth[4]     = { projection.zMin, 1.0f / (projection.zMax - projection.zMin), projection.a, projection.b };
        const float scale[4]     = { range, 0.0f, 0.0f, 0.0f };

        m_device->SetVertexDeclaration(m_declaration);
        m_device->SetVertexShader(m_vertex);
        m_device->SetPixelShader(kind == 0 ? m_debugDepth : m_debugNormals);
        m_device->SetVertexShaderConstantF(0, halfPixel, 1);
        m_device->SetPixelShaderConstantF(0, depth, 1);
        m_device->SetPixelShaderConstantF(1, scale, 1);
        m_device->SetTexture(0, source);
        const HRESULT drawn = m_device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, kQuad, sizeof(Vertex));

        m_device->SetTexture(0, nullptr);
        m_block->Apply();
        return SUCCEEDED(drawn);
    }
}
