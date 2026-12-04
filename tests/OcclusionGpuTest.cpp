// SPDX-License-Identifier: GPL-3.0-or-later
// The occlusion's Direct3D 9 side on a real device (hardware, pure, like the client's): the blocks the GPU makes from an
// INTZ depth match BlockOf on the same depths, the copy to the CPU is ordered without waiting and read once its event
// is done, the occlusion queries of the verifier count the pixels of a box behind a wall and of one in front, the
// timestamps read back, the device's targets are left as found, and a Reset succeeds once everything is released.
// Skipped (77) without a hardware device, INTZ or d3dcompiler_47.dll.

#include "gpu/OcclusionGpu.hpp"
#include "gpu/Programs.hpp"
#include "gpu/SceneGpu.hpp"
#include "occlusion/Occlusion.hpp"
#include "occlusion/Verify.hpp"
#include "scene/Depth.hpp"

#include <wxl/d3d9/Programs.hpp>

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const char* what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) ++g_failures;
    }

    void MakeMatrix(float fovY, float aspect, float nearZ, float farZ, float m[16])
    {
        const float t = std::tan(fovY * 0.5f);
        for (int i = 0; i < 16; ++i) m[i] = 0.0f;
        m[0]  = 1.0f / (aspect * t);
        m[5]  = 1.0f / t;
        m[10] = farZ / (farZ - nearZ);
        m[11] = 1.0f;
        m[14] = -nearZ * farZ / (farZ - nearZ);
    }

    float Dot(scene::Vec3 a, scene::Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    struct Pre
    {
        float x, y, z, rhw;
    };

    struct Plane
    {
        scene::Vec3 n;
        float       d;
        int         x0, y0, x1, y1; ///< the pixel rectangle it covers
    };

    /// The view depth a plane n . P = d puts on the pixel centre (x, y).
    float PlaneDepth(const scene::Projection& p, const Plane& plane, float x, float y, int w, int h)
    {
        const scene::Vec3 r = scene::ViewPosition(p, x / static_cast<float>(w), y / static_cast<float>(h), 1.0f);
        return plane.d / Dot(plane.n, r);
    }

    void DrawPlane(IDirect3DDevice9* device, const scene::Projection& p, const Plane& plane, int w, int h)
    {
        auto corner = [&](int x, int y) {
            return Pre{ static_cast<float>(x), static_cast<float>(y), scene::RawDepth(p, PlaneDepth(p, plane, float(x), float(y), w, h)), 1.0f };
        };
        const Pre quad[4] = { corner(plane.x0, plane.y0), corner(plane.x1, plane.y0), corner(plane.x0, plane.y1), corner(plane.x1, plane.y1) };
        device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Pre));
    }

    /// Many blended full-screen quads: work for the GPU, so that a copy that waited for it would show.
    void Load(IDirect3DDevice9* device, int w, int h, int count)
    {
        device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        device->SetFVF(D3DFVF_XYZRHW);
        const Pre quad[4] = { { 0, 0, 0.5f, 1 }, { float(w), 0, 0.5f, 1 }, { 0, float(h), 0.5f, 1 }, { float(w), float(h), 0.5f, 1 } };
        for (int k = 0; k < count; ++k) device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Pre));
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
    }

    double Now()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return double(t.QuadPart) * 1000.0 / double(f.QuadPart);
    }
}

int main()
{
    if (!wxl::d3d9::CompilerAvailable())
    {
        std::printf("skip: d3dcompiler_47.dll is not available\n");
        return 77;
    }
    if (!scene::Programs::Get().Compile())
    {
        std::printf("FAIL the programs compile: %s\n", scene::Programs::Get().Error().c_str());
        return 1;
    }
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d)
    {
        std::printf("skip: no Direct3D 9\n");
        return 77;
    }
    const int   w = 640, h = 360;
    HWND        window = CreateWindowExA(0, "STATIC", "occlusion-gpu-test", WS_OVERLAPPEDWINDOW, 0, 0, w, h, nullptr, nullptr, nullptr, nullptr);
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed               = TRUE;
    pp.SwapEffect             = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferWidth        = w;
    pp.BackBufferHeight       = h;
    pp.hDeviceWindow          = window;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval   = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device = nullptr;
    // WXL_ADAPTER picks another adapter than the default (the client may draw on a second GPU).
    UINT adapter = D3DADAPTER_DEFAULT;
    if (const char* chosen = std::getenv("WXL_ADAPTER")) adapter = static_cast<UINT>(std::atoi(chosen));
    if (adapter >= d3d->GetAdapterCount()) adapter = D3DADAPTER_DEFAULT;
    for (UINT k = 0; k < d3d->GetAdapterCount(); ++k)
    {
        D3DADAPTER_IDENTIFIER9 id{};
        d3d->GetAdapterIdentifier(k, 0, &id);
        std::printf("     adapter %u: %s%s\n", k, id.Description, k == adapter ? " (used)" : "");
    }
    if (!window || FAILED(d3d->CreateDevice(adapter, D3DDEVTYPE_HAL, window,
                                            D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE | D3DCREATE_FPU_PRESERVE, &pp, &device)))
    {
        std::printf("skip: no hardware device\n");
        return 77;
    }

    {
        // A pure device (the client's) answers no Get of what a state block holds: the viewport among them.
        const D3DVIEWPORT9 set{ 3, 4, 100, 50, 0.0f, 1.0f };
        device->SetViewport(&set);
        D3DVIEWPORT9 got{};
        const HRESULT hr = device->GetViewport(&got);
        Check(SUCCEEDED(hr) && got.Width == 100 && got.Height == 50,
              "the pure device answers GetViewport (the runtime keeps it): the occlusion reads the world's viewport so");
        const D3DVIEWPORT9 whole{ 0, 0, static_cast<DWORD>(w), static_cast<DWORD>(h), 0.0f, 1.0f };
        device->SetViewport(&whole);
    }
    scene::SceneGpu     scene;
    scene::Capabilities caps;
    scene.Probe(device, caps);
    if (!caps.intz)
    {
        std::printf("skip: no INTZ\n");
        return 77;
    }
    std::printf("     adapter: %s\n", caps.adapter.c_str());
    scene::OcclusionGpu gpu;
    const char*         why = nullptr;
    const bool          supported = gpu.Probe(device, why);
    Check(supported, "the device offers what the occlusion needs (G32R32F target, event and occlusion queries)");
    if (!supported)
    {
        std::printf("     %s\n", why ? why : "?");
        return 1;
    }
    std::printf("     GPU timestamps: %s\n", gpu.Timestamps() ? "yes" : "no");

    float m[16];
    MakeMatrix(1.0f, float(w) / float(h), 0.2f, 1000.0f, m);
    scene::Projection p;
    scene::ProjectionFromMatrix(m, 0.0f, 1.0f, p);

    // The world: a wall facing the camera 10 yards away on the left half, a wall tilted away on the right half, the sky
    // above and below.
    const Plane planes[2] = { { { 0, 0, -1 }, -10.0f, 0, h / 6, w / 2, h - h / 6 }, { { 0.6f, 0, -0.8f }, -12.0f, w / 2, h / 6, w, h - h / 6 } };
    Check(scene.CreateDepth(w, h) && scene.BindDepth(nullptr), "an INTZ depth is bound");
    IDirect3DSurface9* beforeTarget = nullptr;
    IDirect3DSurface9* beforeDepth  = nullptr;
    device->GetRenderTarget(0, &beforeTarget);
    device->GetDepthStencilSurface(&beforeDepth);
    device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0);
    device->BeginScene();
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetFVF(D3DFVF_XYZRHW);
    for (const Plane& plane : planes) DrawPlane(device, p, plane, w, h);

    // The verification: a box behind the wall and one in front of it, as queries against the depth just drawn.
    scene::occlusion::Camera camera;
    const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    Check(scene::occlusion::MakeCamera(identity, m, camera), "the camera of the test");
    const scene::Vec3 at = scene::ViewPosition(p, 0.25f, 0.5f, 1.0f);
    auto box = [&](float z0, float z1, float out[6]) {
        out[0] = at.x * z0 - 0.5f, out[1] = at.y * z0 - 0.5f, out[2] = z0;
        out[3] = at.x * z0 + 0.5f, out[4] = at.y * z0 + 0.5f, out[5] = z1;
    };
    float behind[6], before[6];
    box(20.0f, 21.0f, behind);
    box(5.0f, 6.0f, before);
    scene::occlusion::Verifier verifier;
    verifier.NewFrame();
    verifier.Candidate(1, 11, behind, behind + 3);
    verifier.Candidate(1, 22, before, before + 3);
    Check(gpu.OpenQueries(camera.worldToClip, camera.eye), "the queries open");
    Check(verifier.Issue(gpu, 8, 1) == 2, "two queries issued");
    gpu.CloseQueries();

    // Work for the GPU, then the snapshot and its copy: ordered, not waited for.
    Load(device, w, h, 400);
    uint32_t gw = 0, gh = 0;
    const double before0 = Now();
    const int    slot    = gpu.Snapshot(scene.DepthTexture(), 0, 0, w, h, p, gw, gh);
    const double spent   = Now() - before0;
    const bool   doneAtOnce = gpu.Done(slot);
    device->EndScene();
    device->Present(nullptr, nullptr, nullptr, nullptr);
    Check(slot >= 0 && gw == (w + 7) / 8 && gh == (h + 7) / 8, "a snapshot of 80 x 45 blocks is ordered");
    std::printf("     Snapshot (pass + copy order) %.3f ms on the CPU, GetRenderTargetData %.3f ms; done at once: %s\n", spent,
                gpu.CopyMicroseconds() / 1000.0, doneAtOnce ? "yes" : "no");
    Check(gpu.CopyMicroseconds() < 2000.0f, "ordering the copy takes the CPU under 2 ms (it does not wait for the GPU)");

    IDirect3DSurface9* afterTarget = nullptr;
    IDirect3DSurface9* afterDepth  = nullptr;
    device->GetRenderTarget(0, &afterTarget);
    device->GetDepthStencilSurface(&afterDepth);
    Check(afterTarget == beforeTarget && afterDepth == beforeDepth, "the colour and depth targets are left as found");
    if (afterTarget) afterTarget->Release();
    if (afterDepth) afterDepth->Release();
    if (beforeTarget) beforeTarget->Release();
    if (beforeDepth) beforeDepth->Release();

    // Read back once done, asking without waiting.
    std::vector<float> nearZ, farZ;
    int polls = 0;
    const double t0 = Now();
    while (!gpu.Done(slot) && Now() - t0 < 2000.0)
    {
        ++polls;
        Sleep(1);
    }
    Check(gpu.Done(slot) && gpu.Read(slot, nearZ, farZ), "the copy is done and read");
    std::printf("     the copy was done after %d polls (%.1f ms)\n", polls, Now() - t0);

    // A second snapshot, everything made already: what a frame costs the CPU.
    {
        device->BeginScene();
        uint32_t gw2 = 0, gh2 = 0;
        const double s0 = Now();
        const int    again = gpu.Snapshot(scene.DepthTexture(), 0, 0, w, h, p, gw2, gh2);
        const double s1 = Now();
        device->EndScene();
        std::printf("     a second snapshot: %.3f ms on the CPU\n", s1 - s0);
        Check(again >= 0, "a second snapshot is ordered while the first is read");
        const double r0 = Now();
        while (!gpu.Done(again) && Now() - r0 < 2000.0) Sleep(1);
        std::vector<float> n2, f2;
        gpu.Read(again, n2, f2);
    }

    // The blocks against BlockOf on the analytic depths of the same pixels.
    if (nearZ.size() == size_t(gw) * gh)
    {
        int compared = 0, planarSame = 0, planarDiffer = 0;
        float worst = 0.0f;
        for (uint32_t j = 0; j < gh; ++j)
            for (uint32_t i = 0; i < gw; ++i)
            {
                float z[64];
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 8; ++x)
                    {
                        const int px = std::min(w - 1, int(i) * 8 + x), py = std::min(h - 1, int(j) * 8 + y);
                        float     d  = scene::occlusion::kSky;
                        for (const Plane& plane : planes)
                            if (px >= plane.x0 && px < plane.x1 && py >= plane.y0 && py < plane.y1)
                                d = PlaneDepth(p, plane, float(px), float(py), w, h); // Direct3D 9 samples a pixel at its whole position
                        z[y * 8 + x] = d;
                    }
                float en, ef;
                scene::occlusion::BlockOf(z, 8, en, ef);
                const float gn = nearZ[size_t(j) * gw + i], gf = farZ[size_t(j) * gw + i];
                if (ef >= scene::occlusion::kSky)
                {
                    if (gf < scene::occlusion::kSky) ++planarDiffer;
                    continue;
                }
                ++compared;
                worst = std::max({ worst, std::fabs(std::fabs(gn) - std::fabs(en)) / ef, std::fabs(gf - ef) / ef });
                ((gn > 0) == (en > 0) ? planarSame : planarDiffer)++;
            }
        std::printf("     %d blocks of geometry compared: worst relative difference %.6f; one surface or not alike %d, differing %d\n",
                    compared, worst, planarSame, planarDiffer);
        Check(compared > 1000 && worst < 1e-3f, "the GPU's near and far depths of every block match BlockOf's");
        Check(planarDiffer == 0, "the GPU and BlockOf agree on which blocks are one surface and which hold the sky");
    }

    // The queries, read without waiting.
    const double q0 = Now();
    while (verifier.InFlight() && Now() - q0 < 2000.0)
    {
        verifier.Poll(gpu, 2);
        Sleep(1);
    }
    uint32_t keys[4] = {};
    const uint32_t missed = verifier.Take(1, keys, 4);
    Check(verifier.Channel(1).verified == 2, "both queries came back");
    Check(missed == 1 && keys[0] == 22, "the box in front of the wall drew pixels, the one behind none");

    // GPU timestamps around some work.
    if (gpu.Timestamps())
    {
        device->BeginScene();
        gpu.TimerBegin(0);
        Load(device, w, h, 200);
        gpu.TimerEnd(0);
        device->EndScene();
        device->Present(nullptr, nullptr, nullptr, nullptr);
        double   ms[scene::OcclusionGpu::kTimers] = {};
        uint32_t readings[scene::OcclusionGpu::kTimers] = {};
        const double s0 = Now();
        while (!readings[0] && Now() - s0 < 2000.0)
        {
            gpu.PollTimers(ms, readings);
            Sleep(1);
        }
        std::printf("     timestamps: 200 blended full-screen quads took %.3f ms on the GPU\n", readings[0] ? ms[0] : -1.0);
        Check(readings[0] == 1 && ms[0] > 0.0, "a GPU timer reads back");
    }

    // A debug box drawn, and the device reset once everything is released.
    {
        device->BeginScene();
        std::vector<scene::OcclusionGpu::DebugBox> boxes{ { { behind[0], behind[1], behind[2] }, { behind[3], behind[4], behind[5] }, 0xFFFF0000u } };
        gpu.DrawBoxes(boxes, camera.worldToClip, camera.eye);
        device->EndScene();
    }
    // The core raises OnDeviceLost from detours in the device's vtable (Reset, slot 16; Present, 17), which BeginStateBlock
    // would write back: after a snapshot, the queries and the debug boxes, both entries must be as they were.
    {
        void** vtable = *reinterpret_cast<void***>(device);
        void* const reset = vtable[16];
        void* const present = vtable[17];
        device->BeginScene();
        uint32_t gwv = 0, ghv = 0;
        const int slotv = gpu.Snapshot(scene.DepthTexture(), 0, 0, w, h, p, gwv, ghv);
        verifier.NewFrame();
        verifier.Candidate(1, 44, behind, behind + 3);
        if (gpu.OpenQueries(camera.worldToClip, camera.eye))
        {
            verifier.Issue(gpu, 1, 4);
            gpu.CloseQueries();
        }
        std::vector<scene::OcclusionGpu::DebugBox> vb{ { { behind[0], behind[1], behind[2] }, { behind[3], behind[4], behind[5] }, 0xFFFF0000u } };
        gpu.DrawBoxes(vb, camera.worldToClip, camera.eye);
        gpu.TimerBegin(2);
        gpu.TimerEnd(2);
        device->EndScene();
        vtable = *reinterpret_cast<void***>(device);
        Check(slotv >= 0 && vtable[16] == reset && vtable[17] == present,
              "the occlusion's passes leave the device's Reset and Present entries as they were (no BeginStateBlock)");
    }

    // The client's release before its Reset (CGxDeviceD3d::IReleaseD3dResources), reached with a snapshot whose copy is
    // not read yet and queries in flight: everything of the occlusion is released first, and the Reset succeeds.
    {
        device->BeginScene();
        uint32_t gw3 = 0, gh3 = 0;
        Check(gpu.Snapshot(scene.DepthTexture(), 0, 0, w, h, p, gw3, gh3) >= 0, "a snapshot left in flight");
        verifier.NewFrame();
        verifier.Candidate(1, 33, behind, behind + 3);
        if (gpu.OpenQueries(camera.worldToClip, camera.eye))
        {
            verifier.Issue(gpu, 1, 3);
            gpu.CloseQueries();
        }
        device->EndScene();
    }
    std::printf("     alive before the release: %s\n", gpu.Alive().c_str());
    Check(gpu.Alive() != "nothing", "the occlusion holds device objects (target, copies, queries, timers, block, programs)");
    scene.UnbindDepth();
    gpu.ReleaseAll(); // what OcclusionRuntime::ClientReleasing does before the client's release
    verifier.Lost();
    Check(gpu.Alive() == "nothing", "after its release, nothing of the occlusion lives on the device");
    scene.ReleaseAll();
    scene.ReleaseDeviceObjects();
    Check(SUCCEEDED(device->Reset(&pp)), "the device resets once the occlusion's objects are released, a copy and queries in flight");
    uint32_t gw4 = 0, gh4 = 0;
    device->BeginScene();
    Check(scene.CreateDepth(w, h) && gpu.Snapshot(scene.DepthTexture(), 0, 0, w, h, p, gw4, gh4) >= 0,
          "after the Reset the occlusion makes its objects again");
    device->EndScene();
    gpu.ReleaseAll();
    scene.ReleaseAll();
    scene.ReleaseDeviceObjects();

    device->Release();

    // On a device that can be read back (not pure): every state the passes set is what it was after them.
    {
        IDirect3DDevice9* plain = nullptr;
        if (SUCCEEDED(d3d->CreateDevice(adapter, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &plain)))
        {
            scene::SceneGpu     scene2;
            scene::Capabilities caps2;
            scene2.Probe(plain, caps2);
            scene::OcclusionGpu gpu2;
            const char*         why2 = nullptr;
            gpu2.Probe(plain, why2);
            scene2.CreateDepth(w, h);
            scene2.BindDepth(nullptr);
            const D3DRENDERSTATETYPE states[] = { D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ZFUNC, D3DRS_COLORWRITEENABLE, D3DRS_CULLMODE,
                                                  D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE, D3DRS_FOGENABLE, D3DRS_SCISSORTESTENABLE,
                                                  D3DRS_STENCILENABLE, D3DRS_DEPTHBIAS, D3DRS_FILLMODE };
            const DWORD values[] = { D3DZB_TRUE, TRUE, D3DCMP_GREATEREQUAL, 0x5, D3DCULL_CW, TRUE, TRUE, TRUE, TRUE, TRUE, 0x3A000000, D3DFILL_SOLID };
            for (size_t k = 0; k < std::size(states); ++k) plain->SetRenderState(states[k], values[k]);
            plain->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC);
            const D3DVIEWPORT9 part{ 10, 20, 300, 200, 0.1f, 0.9f };
            plain->SetViewport(&part);
            const float constant[4] = { 1, 2, 3, 4 };
            plain->SetVertexShaderConstantF(0, constant, 1);
            plain->SetPixelShaderConstantF(2, constant, 1);
            plain->BeginScene();
            uint32_t gw2 = 0, gh2 = 0;
            const int slot2 = gpu2.Snapshot(scene2.DepthTexture(), 10, 20, 300, 200, p, gw2, gh2);
            scene::occlusion::Verifier v2;
            v2.NewFrame();
            v2.Candidate(0, 1, behind, behind + 3);
            if (gpu2.OpenQueries(camera.worldToClip, camera.eye))
            {
                v2.Issue(gpu2, 1, 1);
                gpu2.CloseQueries();
            }
            std::vector<scene::OcclusionGpu::DebugBox> boxes{ { { behind[0], behind[1], behind[2] }, { behind[3], behind[4], behind[5] }, 0xFFFF0000u } };
            gpu2.DrawBoxes(boxes, camera.worldToClip, camera.eye);
            plain->EndScene();
            bool same = slot2 >= 0;
            for (size_t k = 0; k < std::size(states); ++k)
            {
                DWORD now = 0;
                plain->GetRenderState(states[k], &now);
                if (now != values[k])
                {
                    std::printf("     render state %d is %lu, was %lu\n", int(states[k]), static_cast<unsigned long>(now), static_cast<unsigned long>(values[k]));
                    same = false;
                }
            }
            DWORD filter = 0;
            plain->GetSamplerState(0, D3DSAMP_MINFILTER, &filter);
            D3DVIEWPORT9 vp{};
            plain->GetViewport(&vp);
            float vc[4] = {}, pc[4] = {};
            plain->GetVertexShaderConstantF(0, vc, 1);
            plain->GetPixelShaderConstantF(2, pc, 1);
            IDirect3DVertexShader9* vs = nullptr;
            IDirect3DPixelShader9*  ps = nullptr;
            IDirect3DBaseTexture9*  tex = nullptr;
            plain->GetVertexShader(&vs);
            plain->GetPixelShader(&ps);
            plain->GetTexture(0, &tex);
            same = same && filter == D3DTEXF_ANISOTROPIC && vp.X == 10 && vp.Y == 20 && vp.Width == 300 && vp.Height == 200 &&
                   vp.MinZ == 0.1f && vp.MaxZ == 0.9f && vc[3] == 4 && pc[2] == 3 && !vs && !ps && !tex;
            if (vs) vs->Release();
            if (ps) ps->Release();
            if (tex) tex->Release();
            Check(same, "after the snapshot, the queries and the debug boxes, every state they set is back (a device that reads back)");
            scene2.UnbindDepth();
            gpu2.ReleaseAll();
            scene2.ReleaseAll();
            scene2.ReleaseDeviceObjects();
            plain->Release();
        }
        else
            std::printf("     (no device that reads back its states: the state check is skipped)\n");
    }

    d3d->Release();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
