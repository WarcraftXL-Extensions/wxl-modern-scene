// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading pass as a native program of wxl.gxnative ("wxl-modern-scene/grade"): run by a renderer that draws the
// client's GX stream itself (wxl/abi/GxNative.h), over a full-screen triangle, after the world and before the
// interface. The same arithmetic as programs/ColorGrade.hlsl (the Direct3D 9 pass) and post/ColorGrade.cpp (its CPU twin):
// the scene's colour moved by one or two lookup tables (strips of N slices, N x N wide and N high: slice = blue, column =
// red, row = green), each by its weight.
//
// The renderer reads it compiled by DXC to SPIR-V (SM 6.6, Vulkan 1.3) as Extensions/wxl-modern-scene/shaders/grade.spv:
// a file beside the DLL, never inside it. This build does not make the file.
//
// What the renderer hands the program (its push constant, 64 bytes, abi 1 of WXL_GxNativeFrame::abi):
//   params      device address of the pass's parameter block (GradeParams below), 0 when the pass sends none
//   scene       the scene's colour so far (WXL_GX_NATIVE_READS_SCENE): a bindless image slot (bits 0-15) and a sampler
//               slot (bits 16-31), 0xFFFFFFFF when the renderer could not give it
//   inputs[0]   table A (WXL_GxNativeInput 0: a CGxTex, linear clamp), inputs[1] table B (the same; read only when its
//               weight is above 0)
// SV_Position is in pixels of the target; the scene is a copy of the target of the same size.
//
// GradeParams (16 bytes, sent by post/GradePass.cpp):
//   shape.x  N (the tables' height)
//   shape.y  weight of table A (intensity applied)
//   shape.z  weight of table B (the same); 0: table B is not read
//   shape.w  0

#define NO_SLOT 0xFFFFFFFFu

struct NativePush {
    uint64_t params;
    uint paramBytes;
    uint frame;
    float2 targetSize;
    uint scene;
    uint depth;
    uint inputs[8];
};

[[vk::push_constant]] NativePush g_push;
[[vk::binding(0, 0)]] Texture2D g_textures[];
[[vk::binding(1, 0)]] SamplerState g_samplers[];

/// The table's colour for `c`: the two blue slices around it read bilinearly (pixel centres, inside the slice), mixed by
/// the fraction of blue. Line for line programs/ColorGrade.hlsl's Lut.
float3 Lut(uint slot, float n, float3 c) {
    Texture2D lut = g_textures[NonUniformResourceIndex(slot & 0xFFFFu)];
    SamplerState linearClamp = g_samplers[NonUniformResourceIndex(slot >> 16)];
    const float b = c.b * (n - 1.0);
    const float b0 = floor(b);
    const float f = b - b0;
    const float b1 = min(b0 + 1.0, n - 1.0);
    const float2 rg = float2(c.r * (n - 1.0) + 0.5, c.g * (n - 1.0) + 0.5);
    const float2 uv0 = float2((b0 * n + rg.x) / (n * n), rg.y / n);
    const float2 uv1 = float2((b1 * n + rg.x) / (n * n), rg.y / n);
    return lerp(lut.SampleLevel(linearClamp, uv0, 0).rgb, lut.SampleLevel(linearClamp, uv1, 0).rgb, f);
}

float4 PsMain(float4 position : SV_Position) : SV_Target {
    if (g_push.scene == NO_SLOT) {
        discard;  // no copy of the scene: the target is left as it is
    }
    Texture2D scene = g_textures[NonUniformResourceIndex(g_push.scene & 0xFFFFu)];
    const float3 c = saturate(scene.Load(int3(int2(position.xy), 0)).rgb);
    if (g_push.params == 0 || g_push.paramBytes < 16) {
        return float4(c, 1.0);
    }

    const float4 shape = vk::RawBufferLoad<float4>(g_push.params, 16);
    const float n = shape.x;
    float3 o = c;
    if (n >= 2.0) {
        if (shape.y > 0.0 && g_push.inputs[0] != NO_SLOT) {
            o += (Lut(g_push.inputs[0], n, c) - c) * shape.y;
        }
        if (shape.z > 0.0 && g_push.inputs[1] != NO_SLOT) {
            o += (Lut(g_push.inputs[1], n, c) - c) * shape.z;
        }
    }
    return float4(saturate(o), 1.0);
}
