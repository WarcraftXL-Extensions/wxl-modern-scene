// SPDX-License-Identifier: GPL-3.0-or-later
// The scene depth helper (wxl/d3d9/SceneDepth.hpp, WorldDepth.hpp) on a recording stand-in for the device, a made-up array
// of the client's cached sampler states and a made-up wxl.scene table: the sampler's binding, what is given back, which cache
// entries are marked, when the depth can be read, and the depth range maths. No D3D9 device, no client.

#include "Check.hpp"

#include <wxl/d3d9/SceneDepth.hpp>
#include <wxl/d3d9/WorldDepth.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace
{
    using namespace check;
    namespace d3d9 = wxl::d3d9;

    /// Records what the helper sets, in the shape of the device's own methods.
    struct FakeDevice
    {
        static constexpr int kSamplers = 16;
        static constexpr int kStates = 16;

        IDirect3DBaseTexture9* textures[kSamplers] = {};
        DWORD                  states[kSamplers][kStates] = {};
        int                    textureCalls = 0;
        int                    stateCalls = 0;

        HRESULT SetTexture(DWORD sampler, IDirect3DBaseTexture9* texture)
        {
            ++textureCalls;
            textures[sampler] = texture;
            return S_OK;
        }

        HRESULT SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value)
        {
            ++stateCalls;
            states[sampler][type] = value;
            return S_OK;
        }
    };

    /// Pointers that are never dereferenced: the helper only hands them to the device.
    int g_depthStorage = 0;
    int g_clientStorage = 0;
    IDirect3DBaseTexture9* const kDepth = reinterpret_cast<IDirect3DBaseTexture9*>(&g_depthStorage);
    IDirect3DBaseTexture9* const kClient = reinterpret_cast<IDirect3DBaseTexture9*>(&g_clientStorage);

    constexpr std::size_t kCount = d3d9::kSamplerStateCount;

    void Cache()
    {
        const uint32_t expected[6] = {0x02, 0x12, 0x22, 0x32, 0x42, 0x5A};
        bool same = true;
        for (int k = 0; k < 6; ++k) same = same && d3d9::kSamplerStateEntries[k] == expected[k];
        Check(same, "the cache entries a texture binding sets, from the SDK's field names: mag, min, mip, wrap U, wrap V, anisotropy");
        Check(d3d9::kSceneDepthSampler == 13, "the depth goes on sampler 13");

        uint32_t states[kCount];
        for (uint32_t& s : states) s = 7;
        Check(d3d9::ForgetSamplerStates(states, d3d9::kSceneDepthSampler), "the cache of sampler 13 is marked");
        bool marked = true;
        std::size_t changed = 0;
        for (const uint32_t entry : d3d9::kSamplerStateEntries)
            marked = marked && states[d3d9::kSceneDepthSampler + entry] == d3d9::kSamplerStateUnknown;
        for (const uint32_t s : states) changed += s != 7;
        Check(marked && changed == 6, "the six entries of sampler 13 are unknown, and no other");
        Check(states[0] == 7 && states[11 + 0x02] == 7 && states[12 + 0x02] == 7, "the neighbouring samplers' entries are left");

        for (uint32_t& s : states) s = 7;
        Check(!d3d9::ForgetSamplerStates(nullptr, 13), "no cache: nothing to mark");
        Check(!d3d9::ForgetSamplerStates(states, 100) && !d3d9::ForgetSamplerStates(states, 13, 0x5A + 13),
              "a sampler whose entries do not all lie inside the array writes nothing");
        std::size_t untouched = 0;
        for (const uint32_t s : states) untouched += s == 7;
        Check(untouched == kCount, "the array is as it was after the refused calls");
        Check(d3d9::ForgetSamplerStates(states, 13, 0x5A + 14), "the last entry inside the array is enough");

        uint8_t record[0x4000] = {};
        Check(d3d9::ClientSamplerStates(nullptr) == nullptr, "no device record: no cache");
        Check(reinterpret_cast<uint8_t*>(d3d9::ClientSamplerStates(record)) == record + wxl::offsets::CGxDeviceD3d::fields::m_deviceStates,
              "the cache is at the SDK's m_deviceStates of the device record");
    }

    void Binding()
    {
        FakeDevice device;
        device.textures[12] = kClient;
        device.states[12][D3DSAMP_MINFILTER] = D3DTEXF_LINEAR;
        Check(!d3d9::BindSceneDepth<FakeDevice>(nullptr, kDepth) && !d3d9::BindSceneDepth(&device, nullptr) && device.textureCalls == 0,
              "a null device or a null texture binds nothing");
        Check(d3d9::BindSceneDepth(&device, kDepth), "the depth is bound");
        const DWORD s = d3d9::kSceneDepthSampler;
        Check(device.textures[s] == kDepth, "the INTZ is on sampler 13");
        Check(device.states[s][D3DSAMP_ADDRESSU] == D3DTADDRESS_CLAMP && device.states[s][D3DSAMP_ADDRESSV] == D3DTADDRESS_CLAMP,
              "clamped on both axes");
        Check(device.states[s][D3DSAMP_MINFILTER] == D3DTEXF_POINT && device.states[s][D3DSAMP_MAGFILTER] == D3DTEXF_POINT &&
                  device.states[s][D3DSAMP_MIPFILTER] == D3DTEXF_NONE,
              "point filtered, no mips");
        Check(device.textures[12] == kClient && device.states[12][D3DSAMP_MINFILTER] == D3DTEXF_LINEAR && device.stateCalls == 5,
              "no other sampler is touched");
    }

    void GiveBack()
    {
        // Three frames of binding and giving back, as the water test did on a real device.
        FakeDevice device;
        uint32_t states[kCount];
        for (uint32_t& st : states) st = 7;
        const DWORD s = d3d9::kSceneDepthSampler;
        bool bound = true, given = true;
        for (int frame = 0; frame < 3; ++frame)
        {
            d3d9::BindSceneDepth(&device, kDepth);
            bound = bound && device.textures[s] == kDepth;
            given = given && d3d9::GiveBackSampler(&device, nullptr, states);
        }
        Check(bound && given, "the depth is on sampler 13 while the draw reads it, three frames");
        Check(device.textures[s] == nullptr, "given back: the slot holds what the client's state names (none)");

        bool marked = true;
        for (const uint32_t entry : d3d9::kSamplerStateEntries) marked = marked && states[s + entry] == d3d9::kSamplerStateUnknown;
        Check(marked && states[0] == 7 && states[11 + 0x02] == 7, "the client's cached states of 13 are marked unknown, and only those");

        d3d9::BindSceneDepth(&device, kDepth);
        d3d9::GiveBackSampler(&device, kClient, states);
        Check(device.textures[s] == kClient, "given back: the texture the client's state names is on the sampler again");

        d3d9::BindSceneDepth(&device, kDepth);
        for (uint32_t& st : states) st = 7;
        Check(!d3d9::GiveBackSampler(&device, kClient, nullptr) && device.textures[s] == kClient,
              "without the cache the texture is still given back, and the return value says the cache was not marked");
        Check(!d3d9::GiveBackSampler<FakeDevice>(nullptr, kClient, states), "no device: nothing given back");

        // Another sampler, as the helper is used for a sampler other than the default.
        for (uint32_t& st : states) st = 7;
        d3d9::BindSceneDepth(&device, kDepth, 11);
        d3d9::GiveBackSampler(&device, nullptr, states, 11);
        Check(device.textures[11] == nullptr && states[11 + 0x02] == d3d9::kSamplerStateUnknown && states[13 + 0x02] == 7,
              "a sampler given as an argument is bound and given back in its own entries");
    }

    /// A made-up wxl.scene: the frame and the texture it gives.
    WXL_SceneFrame g_frame;
    void* g_texture = nullptr;

    uint32_t __cdecl GetFrame(WXL_SceneFrame* out)
    {
        std::memcpy(out, &g_frame, sizeof g_frame);
        return g_frame.valid;
    }
    void* __cdecl GetDepthTexture() { return g_texture; }
    void* __cdecl GetNormalTexture() { return nullptr; }
    uint32_t __cdecl CaptureNormals() { return 0; }
    float __cdecl LinearizeDepth(float raw) { return raw; }
    uint32_t __cdecl ViewPosition(float, float, float, float out[3])
    {
        out[0] = out[1] = out[2] = 0.0f;
        return 0;
    }

    const WXL_SceneApi g_table = {sizeof(WXL_SceneApi), WXL_SCENE_API_VERSION, &GetFrame,       &GetDepthTexture,
                                  &GetNormalTexture,    &CaptureNormals,       &LinearizeDepth, &ViewPosition};

    void MakeFrame(uint32_t valid, uint32_t stage)
    {
        std::memset(&g_frame, 0, sizeof g_frame);
        g_frame.structSize = sizeof g_frame;
        g_frame.valid = valid;
        g_frame.stage = stage;
        g_frame.frame = 41;
        g_frame.width = 1280;
        g_frame.height = 720;
        g_frame.projA = -0.2f;
        g_frame.projB = 1.0f;
        g_frame.zMin = 0.0f;
        g_frame.zMax = 0.94f;
    }

    void Reading()
    {
        const wxl::Scene scene(&g_table);
        d3d9::SceneDepthReading at;
        g_texture = &g_depthStorage;

        Check(!d3d9::Readable(nullptr, at) && at.miss == d3d9::DepthMiss::NoService, "no service: no depth");
        const wxl::Scene empty;
        Check(!d3d9::Readable(&empty, at) && at.miss == d3d9::DepthMiss::NoService, "a service without a table: no depth");

        MakeFrame(0, WXL_SCENE_STAGE_STARTED);
        Check(!d3d9::Readable(&scene, at) && at.miss == d3d9::DepthMiss::NotValid, "a frame the scene calls invalid: no depth");
        MakeFrame(1, WXL_SCENE_STAGE_STARTED);
        g_frame.zMax = g_frame.zMin;
        Check(!d3d9::Readable(&scene, at) && at.miss == d3d9::DepthMiss::NotValid, "no depth range: no depth");
        MakeFrame(1, WXL_SCENE_STAGE_STARTED);
        g_frame.width = 0;
        Check(!d3d9::Readable(&scene, at) && at.miss == d3d9::DepthMiss::NotValid, "no size: no depth");

        MakeFrame(1, WXL_SCENE_STAGE_NONE);
        Check(!d3d9::Readable(&scene, at) && at.miss == d3d9::DepthMiss::NotBound && !at.texture, "before the world pass: not bound");
        MakeFrame(1, WXL_SCENE_STAGE_COMPLETE);
        Check(!d3d9::Readable(&scene, at) && at.miss == d3d9::DepthMiss::NotBound, "after the opaque world: not bound");

        MakeFrame(1, WXL_SCENE_STAGE_STARTED);
        g_texture = nullptr;
        Check(!d3d9::Readable(&scene, at) && at.miss == d3d9::DepthMiss::NotValid, "no texture: no depth");
        g_texture = &g_depthStorage;

        bool both = true;
        for (const uint32_t stage : {static_cast<uint32_t>(WXL_SCENE_STAGE_STARTED), static_cast<uint32_t>(WXL_SCENE_STAGE_OPAQUE)})
        {
            MakeFrame(1, stage);
            both = both && d3d9::Readable(&scene, at) && at.miss == d3d9::DepthMiss::None && at.texture == kDepth && at.frame == 41;
        }
        Check(both, "started and opaque: the texture and the frame");
        Check(std::fabs(at.row[2] - 1.0f / 1280.0f) < 1e-9f && std::fabs(at.row[3] - 1.0f / 720.0f) < 1e-9f,
              "the row's texel size");

        // The row turns a raw value into yards: viewZ = row[0] / (raw - row[1]), for a point drawn under zMin..zMax.
        bool yards = true;
        for (const float z : {0.5f, 3.0f, 40.0f, 400.0f})
        {
            const float raw = d3d9::world_depth::RawOf(z, g_frame.zMin, g_frame.zMax, g_frame.projA, g_frame.projB);
            const float back = at.row[0] / (raw - at.row[1]);
            yards = yards && std::fabs(back - z) < z * 1e-2f;
        }
        Check(yards, "the row gives yards back from the raw depth");

        float row[4] = {1, 1, 1, 1};
        d3d9::DepthRow(-0.2f, 1.0f, 0.0f, 1.0f, 0, 0, row);
        Check(row[2] == 0.0f && row[3] == 0.0f, "no size: no texel size");
    }

    void WorldRange()
    {
        namespace wd = d3d9::world_depth;
        float zMin = -1.0f, zMax = -1.0f;
        Check(wd::Range(0.0f, wd::kStockViewportMaxZ, zMin, zMax) && zMin == 0.0f && zMax == wd::kStockViewportMaxZ,
              "the stock world range, 0 to 0.94");
        zMin = zMax = -1.0f;
        Check(!wd::Range(0.5f, 0.5f, zMin, zMax) && !wd::Range(0.5f, 0.4f, zMin, zMax) && !wd::Range(0.0f, 1.5f, zMin, zMax) &&
                  !wd::Range(-0.1f, 0.9f, zMin, zMax) && zMin == -1.0f && zMax == -1.0f,
              "an empty, reversed or out-of-range pair makes no range and is left as it was");
        Check(wd::Range(0.0f, 1.0f, zMin, zMax) && zMax == 1.0f, "a far depth of 1 is a range");
        Check(!wd::Range(0.0f, std::nanf(""), zMin, zMax), "not a number makes no range");

        // The depth against the wrong range: read with 0 to 1, the world's far end is not far.
        const float a = -0.2f, b = 1.0f;
        const float raw = wd::RawOf(1000.0f, 0.0f, 0.94f, a, b);
        const float right = wd::ViewDepth(raw, 0.0f, 0.94f, a, b, 1.0e9f);
        const float wrong = wd::ViewDepth(raw, 0.0f, 1.0f, a, b, 1.0e9f);
        Check(std::fabs(right - 1000.0f) < 3.0f, "with the world's range a far point reads its distance");
        Check(wrong < 4.0f, "with 0 to 1 every point of the world reads a few yards at most");
        Check(wd::ViewDepth(1.0f, 0.0f, 1.0f, a, b, 1.0e9f) == 1.0e9f, "a cleared depth reads as sky");
    }
}

int main()
{
    Cache();
    Binding();
    GiveBack();
    Reading();
    WorldRange();
    return Finish();
}
