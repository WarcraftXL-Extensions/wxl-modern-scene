// SPDX-License-Identifier: GPL-3.0-or-later
// Native Vulkan Ground-Truth Horizon-Based Ambient Occlusion (GTAO)
// for wxl.gxnative v3 ("wxl-modern-scene/ao_prefilter", "wxl-modern-scene/ao_gtao", "wxl-modern-scene/ao_apply").
//
// Runs at OnLiquidRender(pass 1) immediately before height fog, water, transparents, and mist so AO only
// affects pure opaque world geometry (terrain, buildings, characters, props, opaque foliage).
//
// Volumes (wxl-modern-scene):
//   12  kVolumeAoDepth  ceil(W/2) x ceil(H/2) x 1  RGBA16F  (viewZ, viewNormal.xyz)
//   13  kVolumeAoRaw    ceil(W/2) x ceil(H/2) x 1  RG16F    (aoVisibility, viewZ)
//
// Parameter rows (AO_PARAM_ROWS = 2):
//   0   halfW, halfH, fullW, fullH
//   1   radiusYards, strength, fadeStartYards, fadeEndYards

#ifndef WXL_MODERN_SCENE_NATIVE_AO_HLSLI
#define WXL_MODERN_SCENE_NATIVE_AO_HLSLI

#define NO_SLOT         0xFFFFFFFFu
#define AO_PARAM_ROWS   2u
#define AO_SKY_Z        1.0e8
#define AO_PI           3.14159265
#define AO_HALF_PI      1.57079633

// NativeFrame v3 rows (immediately after AO_PARAM_ROWS, aligned to 16 bytes).
#define NF_PROJ         4u
#define NF_VIEWPORT     32u
#define NF_DEPTH_RANGE  33u
#define NF_STATE        41u
#define NF_FLAG_WORLD   1u

struct NativePush {
    uint64_t params;
    uint paramBytes;
    uint frame;
    float2 targetSize;
    uint scene;
    uint depth;
    uint inputs[8];
    uint64_t buffers[6];
    uint groupsX;
    uint groupsY;
    uint groupsZ;
    uint fresh;
};

[[vk::push_constant]] NativePush g_push;
[[vk::binding(0, 0)]] Texture2D g_textures[];
[[vk::binding(1, 0)]] SamplerState g_samplers[];

float4 AoRow(uint i) { return vk::RawBufferLoad<float4>(g_push.params + 16u * i, 16); }

uint64_t AoFrameBase()
{
    const uint offset = ((g_push.paramBytes + 15u) / 16u) * 16u;
    return g_push.params + uint64_t(offset);
}

float4 AoFrameRow(uint i) { return vk::RawBufferLoad<float4>(AoFrameBase() + 16u * i, 16); }
uint4 AoFrameWords(uint i) { return vk::RawBufferLoad<uint4>(AoFrameBase() + 16u * i, 16); }

float AoRawToLinearZ(float raw, float4 depthRange)
{
    const float ndcZ = (raw - depthRange.x) / max(depthRange.y - depthRange.x, 1.0e-6);
    if (ndcZ >= 0.99998) {
        return AO_SKY_Z;
    }
    const float denom = ndcZ - depthRange.w;
    if (abs(denom) < 1.0e-7) {
        return AO_SKY_Z;
    }
    const float z = depthRange.z / denom;
    return (z > 0.0 && z < AO_SKY_Z) ? z : AO_SKY_Z;
}

// Reconstructs view-space position (+X right, +Y up, +Z forward in yards) from pixel coordinates and linear depth.
float3 AoPixelToViewPos(float2 px, float linearZ, float4 viewport, float2 lens)
{
    const float ndcX = 2.0 * (px.x - viewport.x) / max(viewport.z, 1.0) - 1.0;
    const float ndcY = 1.0 - 2.0 * (px.y - viewport.y) / max(viewport.w, 1.0);
    return float3(ndcX * linearZ / max(lens.x, 1.0e-4),
                  ndcY * linearZ / max(lens.y, 1.0e-4),
                  linearZ);
}

uint2 AoPackHalf4(float4 v)
{
    return uint2(f32tof16(v.x) | (f32tof16(v.y) << 16), f32tof16(v.z) | (f32tof16(v.w) << 16));
}

float4 AoUnpackHalf4(uint2 p)
{
    return float4(f16tof32(p.x & 0xFFFFu), f16tof32(p.x >> 16), f16tof32(p.y & 0xFFFFu), f16tof32(p.y >> 16));
}

uint AoPackHalf2(float2 v)
{
    return f32tof16(v.x) | (f32tof16(v.y) << 16);
}

float2 AoUnpackHalf2(uint p)
{
    return float2(f16tof32(p & 0xFFFFu), f16tof32(p >> 16));
}

void AoStoreDepthNormal(uint64_t at, uint2 dims, uint2 c, float4 v)
{
    vk::RawBufferStore<uint2>(at + 8u * uint64_t(c.x + dims.x * c.y), AoPackHalf4(v), 8);
}

float4 AoLoadDepthNormal(uint64_t at, uint2 dims, uint2 c)
{
    return AoUnpackHalf4(vk::RawBufferLoad<uint2>(at + 8u * uint64_t(c.x + dims.x * c.y), 8));
}

void AoStoreRaw(uint64_t at, uint2 dims, uint2 c, float2 v)
{
    vk::RawBufferStore<uint>(at + 4u * uint64_t(c.x + dims.x * c.y), AoPackHalf2(v), 4);
}

float2 AoLoadRaw(uint64_t at, uint2 dims, uint2 c)
{
    return AoUnpackHalf2(vk::RawBufferLoad<uint>(at + 4u * uint64_t(c.x + dims.x * c.y), 4));
}

// Fast accurate acos approximation (polynomial approximation).
float AoFastAcos(float x)
{
    const float a = abs(clamp(x, -1.0, 1.0));
    float res = -0.156583 * a + AO_HALF_PI;
    res *= sqrt(max(1.0 - a, 0.0));
    return (x >= 0.0) ? res : (AO_PI - res);
}

// Multi-bounce ambient occlusion approximation: preserves warm/rich albedo colour in crevices.
float3 AoMultiBounce(float visibility, float3 albedo)
{
    const float3 a =  2.0404 * albedo - 0.3324;
    const float3 b = -4.7951 * albedo + 0.6417;
    const float3 c =  2.7552 * albedo + 0.6903;
    const float x = visibility;
    return max(float3(x, x, x), ((x * a + b) * x + c) * x);
}

#endif
