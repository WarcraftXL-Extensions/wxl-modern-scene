// SPDX-License-Identifier: GPL-3.0-or-later
// Shared wxl.gxnative v4 NativeFrame layout, semantic 8-bit stencil constants,
// environment flags, and shared per-frame point/spot light BDA helpers for native HLSL programs.
// Matches ms/render/native/NativeInterface.h (rows 0..60, 976 bytes).

#ifndef WXL_MODERN_SCENE_NATIVE_FRAME_HLSLI
#define WXL_MODERN_SCENE_NATIVE_FRAME_HLSLI

#define RENDER_NATIVE_NO_SLOT 0xFFFFFFFFu
#define RENDER_NATIVE_FRAME_ROWS 61u
#define RENDER_NATIVE_SKY_DEPTH 1.0e9

// NativeFrame v3 rows (0..44).
#define RENDER_NATIVE_FRAME_VIEW                        0u
#define RENDER_NATIVE_FRAME_PROJECTION                  4u
#define RENDER_NATIVE_FRAME_VIEW_PROJECTION             8u
#define RENDER_NATIVE_FRAME_INVERSE_VIEW_PROJECTION     12u
#define RENDER_NATIVE_FRAME_PREV_VIEW                   16u
#define RENDER_NATIVE_FRAME_PREV_PROJECTION             20u
#define RENDER_NATIVE_FRAME_PREV_VIEW_PROJECTION        24u
#define RENDER_NATIVE_FRAME_PREV_INVERSE_VIEW_PROJECTION 28u
#define RENDER_NATIVE_FRAME_VIEWPORT                    32u
#define RENDER_NATIVE_FRAME_DEPTH_RANGE                 33u
#define RENDER_NATIVE_FRAME_PREV_VIEWPORT               34u
#define RENDER_NATIVE_FRAME_PREV_DEPTH_RANGE            35u
#define RENDER_NATIVE_FRAME_CAMERA                      36u
#define RENDER_NATIVE_FRAME_PREV_CAMERA                 37u
#define RENDER_NATIVE_FRAME_WINDOW                      38u
#define RENDER_NATIVE_FRAME_TIME                        39u
#define RENDER_NATIVE_FRAME_CLOCK                       40u
#define RENDER_NATIVE_FRAME_STATE                       41u
#define RENDER_NATIVE_FRAME_SLOTS                       42u
#define RENDER_NATIVE_FRAME_HIZ                         43u
#define RENDER_NATIVE_FRAME_HIZ_ADDRESS                 44u

// NativeFrame v4 rows strictly appended after row 44 (45..60).
#define RENDER_NATIVE_FRAME_SUN_DIR                     45u
#define RENDER_NATIVE_FRAME_MOON_DIR                    46u
#define RENDER_NATIVE_FRAME_SUN_COLOR                   47u
#define RENDER_NATIVE_FRAME_DIRECT_COLOR                48u
#define RENDER_NATIVE_FRAME_AMBIENT_COLOR               49u
#define RENDER_NATIVE_FRAME_SKY_TOP                     50u
#define RENDER_NATIVE_FRAME_SKY_MIDDLE                  51u
#define RENDER_NATIVE_FRAME_SKY_BAND1                   52u
#define RENDER_NATIVE_FRAME_SKY_BAND2                   53u
#define RENDER_NATIVE_FRAME_SKY_SMOG                    54u
#define RENDER_NATIVE_FRAME_SKY_FOG                     55u
#define RENDER_NATIVE_FRAME_FOG_COLOR                   56u
#define RENDER_NATIVE_FRAME_FOG_PARAMS                  57u
#define RENDER_NATIVE_FRAME_WEATHER                     58u
#define RENDER_NATIVE_FRAME_SKYBOX                      59u
#define RENDER_NATIVE_FRAME_LIGHTS_ROW                  60u

// NativeFrame::state.x bitmask.
#define RENDER_NATIVE_FRAME_WORLD        0x1u
#define RENDER_NATIVE_FRAME_PREV_WORLD   0x2u
#define RENDER_NATIVE_FRAME_LINEAR_DEPTH 0x4u
#define RENDER_NATIVE_FRAME_HISTORY      0x8u
#define RENDER_NATIVE_FRAME_STENCIL      0x10u
#define RENDER_NATIVE_FRAME_ENV          0x20u
#define RENDER_NATIVE_FRAME_LIGHTS       0x40u

// Semantic 8-bit stencil categories (NativeFrame::slots.y, bits 0..5 = category, bit 6 = indoor).
#define RENDER_STENCIL_SKY           0u
#define RENDER_STENCIL_TERRAIN       1u
#define RENDER_STENCIL_WMO           2u
#define RENDER_STENCIL_M2            3u
#define RENDER_STENCIL_CHARACTER     4u
#define RENDER_STENCIL_WATER         5u
#define RENDER_STENCIL_TRANSPARENT   6u
#define RENDER_STENCIL_CATEGORY_MASK 0x3Fu
#define RENDER_STENCIL_INDOOR_BIT    0x40u

// NativeFrame::skybox.w (envFlags) bitmask.
#define RENDER_NATIVE_ENV_VALID             0x1u
#define RENDER_NATIVE_ENV_FROM_RETAIL_LIGHT 0x2u
#define RENDER_NATIVE_ENV_HAS_OVERRIDE_SUN  0x4u
#define RENDER_NATIVE_ENV_INDOOR            0x8u

// Shared 48-byte WXL_GxNativeLight / NativePointLight packing flags (row2.x low 16 bits):
//   row0 (float4, +0):  position.xyz, radius (attenuationEnd in yards; <= 0 disables)
//   row1 (float4, +16): color.rgb (linear RGB, day/flicker baked), intensity
//   row2 (uint4,  +32):
//     .x: flags (bit 0 = spot, bit 1 = explicit c/q attenuation, bit 2 = spot dir.z < 0) | (f32tof16(c) << 16)
//     .y: asuint(quadratic)
//     .z: f32tof16(spotDir.x) | (f32tof16(spotDir.y) << 16)
//     .w: f32tof16(cosInner)  | (f32tof16(cosOuter)  << 16)
#define NATIVE_LIGHT_STRIDE_BYTES 48u
#define NATIVE_LIGHT_FLAG_SPOT    0x1u
#define NATIVE_LIGHT_FLAG_ATTEN   0x2u
#define NATIVE_LIGHT_FLAG_DIR_NEG 0x4u

uint64_t NativeFrameBaseAddr(uint64_t params, uint paramBytes)
{
    const uint aligned = ((paramBytes + 15u) / 16u) * 16u;
    return params + uint64_t(aligned);
}

float4 NativeFrameLoadRow(uint64_t params, uint paramBytes, uint row)
{
    return vk::RawBufferLoad<float4>(NativeFrameBaseAddr(params, paramBytes) + 16u * uint64_t(row), 16);
}

uint4 NativeFrameLoadWords(uint64_t params, uint paramBytes, uint row)
{
    return vk::RawBufferLoad<uint4>(NativeFrameBaseAddr(params, paramBytes) + 16u * uint64_t(row), 16);
}

float4x4 NativeFrameLoadMatrix(uint64_t params, uint paramBytes, uint row)
{
    return float4x4(
        NativeFrameLoadRow(params, paramBytes, row + 0u),
        NativeFrameLoadRow(params, paramBytes, row + 1u),
        NativeFrameLoadRow(params, paramBytes, row + 2u),
        NativeFrameLoadRow(params, paramBytes, row + 3u));
}

uint64_t NativeLightsAddrFromRow(uint4 lightsRow)
{
    return uint64_t(lightsRow.x) | (uint64_t(lightsRow.y) << 32);
}

// Evaluates spot cone and attenuation for one shared 48-byte NativePointLight at `lightAddr`.
// Returns false if the light does not reach `worldPos` (fast radius check before loading rows 1..2).
bool EvalNativeLightTerms(uint64_t lightAddr, float3 worldPos,
                          out float3 outColor, out float3 outToLightDir, out float outAtten)
{
    outColor = float3(0.0, 0.0, 0.0);
    outToLightDir = float3(0.0, 0.0, 1.0);
    outAtten = 0.0;

    const float4 p0 = vk::RawBufferLoad<float4>(lightAddr + 0u, 16);
    const float radius = p0.w;
    if (!(radius > 1.0e-3)) {
        return false;
    }
    const float3 toLight = p0.xyz - worldPos;
    const float d2 = dot(toLight, toLight);
    if (d2 >= radius * radius) {
        return false;
    }
    const float d = sqrt(max(d2, 1.0e-6));
    const float w = 1.0 - smoothstep(0.0, 1.0, saturate(d * (4.0 / radius) - 3.0));
    if (w <= 0.001) {
        return false;
    }

    const float3 L = toLight / d;
    const float4 p1 = vk::RawBufferLoad<float4>(lightAddr + 16u, 16);
    const uint4 p2 = vk::RawBufferLoad<uint4>(lightAddr + 32u, 16);
    const uint lflags = p2.x;

    float cone = 1.0;
    if ((lflags & NATIVE_LIGHT_FLAG_SPOT) != 0u) {
        const float dx = f16tof32(p2.z & 0xFFFFu);
        const float dy = f16tof32(p2.z >> 16);
        const float dzAbs = sqrt(max(1.0 - dx * dx - dy * dy, 0.0));
        const float3 spotDir = float3(dx, dy, (lflags & NATIVE_LIGHT_FLAG_DIR_NEG) != 0u ? -dzAbs : dzAbs);
        const float cosInner = f16tof32(p2.w & 0xFFFFu);
        const float cosOuter = f16tof32(p2.w >> 16);
        const float cosAngle = dot(-L, spotDir);
        cone = smoothstep(cosOuter, max(cosInner, cosOuter + 1.0e-4), cosAngle);
        if (cone <= 0.001) {
            return false;
        }
    }

    float attenC = 1.0;
    float attenQ = 15.0 / max(radius * radius, 1.0);
    if ((lflags & NATIVE_LIGHT_FLAG_ATTEN) != 0u) {
        attenC = f16tof32(lflags >> 16);
        attenQ = asfloat(p2.y);
    }

    outColor = p1.rgb * p1.w;
    outToLightDir = L;
    outAtten = (w * cone) / max(attenC + attenQ * d2, 0.25);
    return true;
}

#endif
