// SPDX-License-Identifier: GPL-3.0-or-later
// On a real Direct3D 9 device (hardware, pure, like the client's): INTZ is offered, the world's depth can be drawn into it
// and read back by the normal pass, the pass leaves the device's targets as it found them, and the targets survive a Reset
// (which D3D9 refuses while a default-pool resource lives). Skipped (77) without a hardware device or d3dcompiler_47.dll.

#include "gpu/Programs.hpp"
#include "gpu/SceneGpu.hpp"
#include "scene/Depth.hpp"
#include "scene/Targets.hpp"

#include <wxl/d3d9/Programs.hpp>

#include <windows.h>
#include <d3d9.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
    int  g_failures = 0;
    bool g_experiment = false; ///< what is checked is reported, not counted

    void Check(bool ok, const char* what)
    {
        std::printf("%s %s\n", g_experiment ? (ok ? "exp+" : "exp-") : (ok ? "ok  " : "FAIL"), what);
        if (!ok && !g_experiment) ++g_failures;
    }

    float HalfToFloat(uint16_t h)
    {
        const int sign = (h >> 15) & 1, exponent = (h >> 10) & 31, mantissa = h & 1023;
        float     value;
        if (exponent == 0) value = std::ldexp(static_cast<float>(mantissa), -24);
        else if (exponent == 31) value = mantissa ? NAN : INFINITY;
        else value = std::ldexp(static_cast<float>(mantissa | 1024), exponent - 25);
        return sign ? -value : value;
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

    /// Draws the plane n . P = d over the pixel rectangle as pre-transformed triangles whose z is the depth-buffer value
    /// (linear on the screen for a plane, so the rasteriser reproduces it exactly).
    void DrawPlane(IDirect3DDevice9* device, const scene::Projection& p, scene::Vec3 n, float d, int x0, int y0, int x1, int y1, int w, int h)
    {
        auto corner = [&](int x, int y) {
            const scene::Vec3 r   = scene::ViewPosition(p, static_cast<float>(x) / static_cast<float>(w), static_cast<float>(y) / static_cast<float>(h), 1.0f);
            const float       z   = d / Dot(n, r);
            return Pre{ static_cast<float>(x), static_cast<float>(y), scene::RawDepth(p, z), 1.0f };
        };
        const Pre quad[4] = { corner(x0, y0), corner(x1, y0), corner(x0, y1), corner(x1, y1) };
        device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Pre));
    }

    bool MakeDevice(IDirect3D9* d3d, HWND window, UINT width, UINT height, D3DMULTISAMPLE_TYPE samples, IDirect3DDevice9*& device,
                    D3DPRESENT_PARAMETERS& pp)
    {
        pp                         = D3DPRESENT_PARAMETERS{};
        pp.Windowed                = TRUE;
        pp.SwapEffect              = D3DSWAPEFFECT_DISCARD;
        pp.BackBufferFormat        = D3DFMT_UNKNOWN;
        pp.BackBufferWidth         = width;
        pp.BackBufferHeight        = height;
        pp.hDeviceWindow           = window;
        pp.EnableAutoDepthStencil  = TRUE;
        pp.AutoDepthStencilFormat  = D3DFMT_D24S8;
        pp.MultiSampleType         = samples;
        pp.PresentationInterval    = D3DPRESENT_INTERVAL_IMMEDIATE;
        const DWORD flags = D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE | D3DCREATE_FPU_PRESERVE;
        return SUCCEEDED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, flags, &pp, &device));
    }

    /// The normals the GPU made, read back: width * height * 4 floats (rgba).
    bool ReadBack(IDirect3DDevice9* device, IDirect3DTexture9* texture, std::vector<float>& out, UINT& width, UINT& height)
    {
        IDirect3DSurface9* surface = nullptr;
        texture->GetSurfaceLevel(0, &surface);
        D3DSURFACE_DESC desc{};
        surface->GetDesc(&desc);
        IDirect3DSurface9* system = nullptr;
        bool               ok = SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &system, nullptr)) &&
                  SUCCEEDED(device->GetRenderTargetData(surface, system));
        if (ok)
        {
            D3DLOCKED_RECT locked{};
            ok = SUCCEEDED(system->LockRect(&locked, nullptr, D3DLOCK_READONLY));
            if (ok)
            {
                width = desc.Width;
                height = desc.Height;
                out.assign(static_cast<size_t>(width) * height * 4, 0.0f);
                for (UINT y = 0; y < height; ++y)
                {
                    const uint8_t* row = static_cast<const uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch;
                    for (UINT x = 0; x < width; ++x)
                    {
                        float* pixel = &out[(static_cast<size_t>(y) * width + x) * 4];
                        if (desc.Format == D3DFMT_A16B16G16R16F)
                        {
                            const uint16_t* h = reinterpret_cast<const uint16_t*>(row) + x * 4;
                            for (int c = 0; c < 4; ++c) pixel[c] = HalfToFloat(h[c]);
                        }
                        else // A8R8G8B8: b, g, r, a in memory
                        {
                            const uint8_t* b = row + x * 4;
                            pixel[0] = b[2] / 255.0f;
                            pixel[1] = b[1] / 255.0f;
                            pixel[2] = b[0] / 255.0f;
                            pixel[3] = b[3] / 255.0f;
                        }
                    }
                }
                system->UnlockRect();
            }
        }
        if (system) system->Release();
        surface->Release();
        return ok;
    }

    float AngleTo(const float* rgba, scene::Vec3 expected)
    {
        const scene::Vec3 n{ scene::DecodeUnit(rgba[0]), scene::DecodeUnit(rgba[1]), scene::DecodeUnit(rgba[2]) };
        const float       length = std::sqrt(Dot(n, n));
        if (!(length > 0.0f)) return 3.0f;
        return std::acos(std::fmax(-1.0f, std::fmin(1.0f, Dot(n, expected) / length)));
    }

    /// One frame of the scene on the device: bind, draw two walls, unbind, make the normals; checks what came out.
    void RunFrame(scene::SceneGpu& gpu, IDirect3DDevice9* device, scene::Targets& targets, UINT w, UINT h, const char* label,
                  uint32_t samples = 0)
    {
        const bool usable = targets.BeginFrame(w, h, samples);
        Check(usable, label);
        if (!usable) return;

        IDirect3DSurface9* beforeDepth = nullptr;
        IDirect3DSurface9* beforeTarget = nullptr;
        device->GetDepthStencilSurface(&beforeDepth);
        device->GetRenderTarget(0, &beforeTarget);

        Check(gpu.BindDepth(nullptr) && gpu.DepthBound(), "the INTZ surface becomes the depth buffer");
        IDirect3DSurface9* bound = nullptr;
        device->GetDepthStencilSurface(&bound);
        Check(bound != nullptr && bound != beforeDepth, "the device reports a depth surface other than the client's");
        if (bound) bound->Release();

        float m[16];
        MakeMatrix(1.0f, static_cast<float>(w) / static_cast<float>(h), 0.2f, 1000.0f, m);
        scene::Projection p;
        scene::ProjectionFromMatrix(m, 0.0f, 1.0f, p);

        device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0);
        device->BeginScene();
        device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
        device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        device->SetRenderState(D3DRS_LIGHTING, FALSE);
        device->SetFVF(D3DFVF_XYZRHW);
        const int hw = static_cast<int>(w), hh = static_cast<int>(h);
        // Left: a wall facing the camera 10 yards away. Right: a wall tilted away, through 15 yards ahead.
        DrawPlane(device, p, { 0.0f, 0.0f, -1.0f }, -10.0f, 0, hh / 6, hw / 2, hh - hh / 6, hw, hh);
        DrawPlane(device, p, { 0.6f, 0.0f, -0.8f }, -12.0f, hw / 2, hh / 6, hw, hh - hh / 6, hw, hh);
        device->EndScene();

        gpu.UnbindDepth();
        IDirect3DSurface9* afterDepth = nullptr;
        device->GetDepthStencilSurface(&afterDepth);
        Check(afterDepth == beforeDepth, "unbinding gives the client's depth surface back");
        if (afterDepth) afterDepth->Release();

        scene::Window window;
        Check(gpu.DrawNormals(p, window), "the normal pass runs");
        IDirect3DSurface9* nowDepth = nullptr;
        IDirect3DSurface9* nowTarget = nullptr;
        device->GetDepthStencilSurface(&nowDepth);
        device->GetRenderTarget(0, &nowTarget);
        Check(nowDepth == beforeDepth && nowTarget == beforeTarget, "the normal pass leaves the colour and depth targets as it found them");
        if (nowDepth) nowDepth->Release();
        if (nowTarget) nowTarget->Release();
        if (beforeDepth) beforeDepth->Release();
        if (beforeTarget) beforeTarget->Release();

        std::vector<float> normals;
        UINT               nw = 0, nh = 0;
        Check(ReadBack(device, gpu.NormalTexture(), normals, nw, nh) && nw == w && nh == h, "the normals read back at the screen's size");
        if (normals.empty()) return;

        auto pixel = [&](UINT x, UINT y) { return &normals[(static_cast<size_t>(y) * nw + x) * 4]; };
        float worstLeft = 0.0f, worstRight = 0.0f;
        int   countedLeft = 0, countedRight = 0;
        for (UINT y = h / 6 + 3; y < h - h / 6 - 3; y += 2)
        {
            for (UINT x = 3; x < w / 2 - 3; x += 2)
            {
                worstLeft = std::fmax(worstLeft, AngleTo(pixel(x, y), { 0.0f, 0.0f, -1.0f }));
                ++countedLeft;
            }
            for (UINT x = w / 2 + 3; x < w - 3; x += 2)
            {
                worstRight = std::fmax(worstRight, AngleTo(pixel(x, y), { 0.6f, 0.0f, -0.8f }));
                ++countedRight;
            }
        }
        std::printf("     worst angle: wall %.4f rad over %d pixels, tilted wall %.4f rad over %d pixels\n", worstLeft, countedLeft, worstRight, countedRight);
        Check(worstLeft < 0.05f, "the GPU's normals of the wall facing the camera are (0, 0, -1)");
        Check(worstRight < 0.05f, "the GPU's normals of the tilted wall match its plane");
        Check(pixel(w / 4, 2)[3] < 0.01f && pixel(w / 4, h - 2)[3] < 0.01f, "the sky above and below the walls has alpha 0");
        Check(pixel(w / 4, h / 2)[3] > 0.99f, "geometry has alpha 1");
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
    HWND window = CreateWindowExA(0, "STATIC", "scene-gpu-test", WS_OVERLAPPEDWINDOW, 0, 0, 640, 360, nullptr, nullptr, nullptr, nullptr);
    IDirect3DDevice9*     device = nullptr;
    D3DPRESENT_PARAMETERS pp;
    if (!window || !MakeDevice(d3d, window, 320, 180, D3DMULTISAMPLE_NONE, device, pp))
    {
        std::printf("skip: no hardware device\n");
        return 77;
    }

    scene::SceneGpu gpu;
    scene::Capabilities caps;
    Check(gpu.Probe(device, caps), "the device is probed");
    std::printf("     adapter: %s, INTZ %s%s%s, normals %s\n", caps.adapter.c_str(), caps.intz ? "yes" : "no", caps.detail.empty() ? "" : " ", caps.detail.c_str(),
                caps.normalsHalf ? "16-bit float" : "8-bit");
    if (!caps.intz)
    {
        std::printf("skip: this device has no INTZ\n");
        return 77;
    }
    Check(caps.samples == 0, "a back buffer without multisampling reports 0 samples");

    scene::Targets targets(gpu);
    targets.SetIntzSupported(true);
    RunFrame(gpu, device, targets, 320, 180, "the targets are made for the back buffer");

    // The loss: D3D9 refuses a Reset while a default-pool resource of ours lives.
    targets.DeviceLost();
    gpu.ReleaseDeviceObjects();
    pp.BackBufferWidth  = 400;
    pp.BackBufferHeight = 225;
    const HRESULT reset = device->Reset(&pp);
    Check(SUCCEEDED(reset), "the device resets after the targets were released (no default-pool resource left behind)");
    if (FAILED(reset)) std::printf("     Reset 0x%08lX\n", static_cast<unsigned long>(reset));
    targets.DeviceReset();
    RunFrame(gpu, device, targets, 400, 225, "after the reset the targets are made again for the new size");

    // The core raises OnDeviceLost from a detour it writes into the device's vtable (Reset, slot 16; Present, 17). The
    // runtime keeps that vtable per device and writes it back whole on BeginStateBlock, which takes the detours out: the
    // client's next Reset then reaches no extension, a default-pool resource left alive makes it fail, and the client
    // retries it every frame. The scene's passes use CreateStateBlock only: the entries must stay as they were.
    {
        void** vtable = *reinterpret_cast<void***>(device);
        void* const reset   = vtable[16];
        void* const present = vtable[17];
        RunFrame(gpu, device, targets, 400, 225, "a frame with the normal pass");
        scene::Projection p;
        float m[16];
        MakeMatrix(1.0f, 400.0f / 225.0f, 0.2f, 1000.0f, m);
        scene::ProjectionFromMatrix(m, 0.0f, 1.0f, p);
        gpu.DrawDebug(0, p, 200.0f);
        gpu.DrawDebug(1, p, 200.0f);
        vtable = *reinterpret_cast<void***>(device);
        Check(vtable[16] == reset && vtable[17] == present,
              "the scene's passes leave the device's Reset and Present entries as they were (no BeginStateBlock)");

        // What the runtime does on BeginStateBlock, shown (not counted): an entry written over is put back.
        void* const marker = reinterpret_cast<void*>(&MakeMatrix);
        DWORD       old    = 0;
        VirtualProtect(&vtable[16], sizeof(void*), PAGE_EXECUTE_READWRITE, &old);
        vtable[16] = marker;
        IDirect3DStateBlock9* recorded = nullptr;
        device->BeginStateBlock();
        device->SetTexture(12, nullptr);
        device->EndStateBlock(&recorded);
        vtable = *reinterpret_cast<void***>(device);
        std::printf("     BeginStateBlock %s an entry written into the device's vtable\n",
                    vtable[16] == marker ? "keeps" : "writes over");
        if (vtable[16] == marker) vtable[16] = reset;
        VirtualProtect(&vtable[16], sizeof(void*), old, &old);
        if (recorded) recorded->Release();
    }

    // The client's own release before its Reset (CGxDeviceD3d::IReleaseD3dResources), reached while the world is drawn
    // (a loading-screen present during a file read of the world pass): the engine keeps a reference to its default
    // depth surface in a pointer (m_defDepthSurface) that follows the INTZ surface while it is bound, and releases it.
    // The scene gives everything back first, so the pointer holds the client's own surface when the client releases it
    // and the Reset finds nothing of anyone's left.
    {
        void* engineDepth = nullptr; // what IStateSetD3DDefaults keeps: a reference of its own
        device->GetDepthStencilSurface(reinterpret_cast<IDirect3DSurface9**>(&engineDepth));
        Check(targets.BeginFrame(400, 225, 0) && gpu.BindDepth(&engineDepth) && gpu.SlotPatched(),
              "while the world is drawn the engine's pointer follows the INTZ surface");
        Check(gpu.IsDepthSurface(engineDepth), "the engine's pointer holds the INTZ surface");

        targets.DeviceLost(); // what the scene does before the client's release
        gpu.ReleaseDeviceObjects();
        Check(engineDepth != nullptr && !gpu.IsDepthSurface(engineDepth) && gpu.Alive() == "nothing",
              "before the client's release, its pointer holds its own surface again and nothing of ours lives");
        IDirect3DSurface9* bound = nullptr;
        device->GetDepthStencilSurface(&bound);
        Check(bound == engineDepth, "the device's depth buffer is the client's again");
        if (bound) bound->Release();

        static_cast<IDirect3DSurface9*>(engineDepth)->Release(); // the client's release
        engineDepth = nullptr;
        const HRESULT clientReset = device->Reset(&pp);
        Check(SUCCEEDED(clientReset), "the client's Reset succeeds after its release in the middle of the world");
        if (FAILED(clientReset)) std::printf("     Reset 0x%08lX\n", static_cast<unsigned long>(clientReset));
        targets.DeviceReset();
        RunFrame(gpu, device, targets, 400, 225, "after the client's reset the targets come back");
    }

    // Multisampling. D3D9 says a depth surface must be multisampled like the colour target it is bound with, and INTZ is
    // not: by default the targets refuse such a back buffer. With the opt-in they go ahead, which the spec leaves
    // undefined; what this driver does with it is reported (not counted).
    for (const D3DMULTISAMPLE_TYPE type : { D3DMULTISAMPLE_2_SAMPLES, D3DMULTISAMPLE_4_SAMPLES, D3DMULTISAMPLE_8_SAMPLES })
    {
        DWORD quality = 0;
        if (FAILED(d3d->CheckDeviceMultiSampleType(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, TRUE, type, &quality))) continue;
        const int samples = static_cast<int>(type);
        std::printf("     -- %dx multisampling\n", samples);
        targets.DeviceLost();
        gpu.ReleaseDeviceObjects();
        pp.MultiSampleType = type;
        if (FAILED(device->Reset(&pp)))
        {
            std::printf("     (the device would not reset with %dx multisampling)\n", samples);
            pp.MultiSampleType = D3DMULTISAMPLE_NONE;
            device->Reset(&pp);
            continue;
        }
        targets.DeviceReset();
        scene::Capabilities msaa;
        gpu.Probe(device, msaa);
        Check(msaa.samples == static_cast<uint32_t>(type), "a multisampled back buffer is reported as such");
        Check(!targets.BeginFrame(400, 225, msaa.samples) && targets.GetStatus() == scene::Status::Multisampled,
              "by default the targets refuse a multisampled back buffer");

        scene::Config allow;
        allow.multisampled = true;
        targets.Configure(allow);
        g_experiment = true;
        RunFrame(gpu, device, targets, 400, 225, "with the opt-in, the targets are made and the frame reads back", msaa.samples);
        g_experiment = false;
        targets.Configure(scene::Config{});

        targets.DeviceLost();
        gpu.ReleaseDeviceObjects();
        pp.MultiSampleType = D3DMULTISAMPLE_NONE;
        Check(SUCCEEDED(device->Reset(&pp)), "the device resets back to no multisampling");
        targets.DeviceReset();
        RunFrame(gpu, device, targets, 400, 225, "without multisampling again, the targets come back");
    }

    targets.DeviceLost();
    gpu.ReleaseDeviceObjects();
    device->Release();
    d3d->Release();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
