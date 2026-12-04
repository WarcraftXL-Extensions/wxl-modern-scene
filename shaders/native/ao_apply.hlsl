// SPDX-License-Identifier: GPL-3.0-or-later
// Pass 3 of native GTAO ("wxl-modern-scene/ao_apply"):
// Full-resolution joint-bilateral depth-aware spatial denoise + multi-bounce AO composite
// over the pure opaque world colour buffer (before height fog, water, transparents, and mist).

#include "ao.hlsli"

float3 SampleScene(float2 uv)
{
    Texture2D tex = g_textures[NonUniformResourceIndex(g_push.scene & 0xFFFFu)];
    SamplerState smp = g_samplers[NonUniformResourceIndex(g_push.scene >> 16)];
    return tex.SampleLevel(smp, saturate(uv), 0.0).rgb;
}

float4 PsMain(float4 position : SV_Position) : SV_Target
{
    if (g_push.params == 0 || g_push.paramBytes < AO_PARAM_ROWS * 16u ||
        g_push.scene == NO_SLOT || g_push.depth == NO_SLOT || g_push.buffers[0] == 0) {
        discard;
    }

    const uint4 frameState = AoFrameWords(NF_STATE);
    if ((frameState.x & NF_FLAG_WORLD) == 0u) {
        discard;
    }

    const float4 dimsRow = AoRow(0);
    const uint2 halfDims = uint2(dimsRow.xy + 0.5);
    const uint2 fullDims = uint2(dimsRow.zw + 0.5);
    const int2 ipx = int2(position.xy);
    if (ipx.x < 0 || ipx.y < 0 || uint(ipx.x) >= fullDims.x || uint(ipx.y) >= fullDims.y) {
        discard;
    }

    const float4 depthRange = AoFrameRow(NF_DEPTH_RANGE);
    Texture2D depthTex = g_textures[NonUniformResourceIndex(g_push.depth & 0xFFFFu)];
    const float rawDepth = depthTex.Load(int3(ipx, 0)).r;
    const float centerZ = AoRawToLinearZ(rawDepth, depthRange);

    const float4 cfg = AoRow(1);
    const float strength = cfg.y;
    const float fadeEnd = max(cfg.w, 20.0);

    // Leave sky and far-beyond-fade pixels untouched (zero wasted work, zero sky darkening).
    if (centerZ >= fadeEnd + 2.0 || centerZ <= 0.05 || strength <= 0.001) {
        discard;
    }

    // Joint-bilateral 3x3 depth-aware spatial denoise & upsample from half-resolution GTAO volume 13.
    const float2 halfPos = position.xy * 0.5 - 0.5;
    const int2 baseHalf = int2(round(halfPos));
    const float invDepthSigma = 1.0 / (0.045 * centerZ + 0.08);

    float visSum = 0.0;
    float weightSum = 0.0;

    [unroll] for (int dy = -1; dy <= 1; ++dy) {
        [unroll] for (int dx = -1; dx <= 1; ++dx) {
            const int2 c = clamp(baseHalf + int2(dx, dy), int2(0, 0), int2(halfDims) - 1);
            const float2 s = AoLoadRaw(g_push.buffers[0], halfDims, uint2(c));
            const float dZ = abs(s.y - centerZ) * invDepthSigma;
            const float spatialW = (dx == 0 && dy == 0) ? 1.0 : ((dx == 0 || dy == 0) ? 0.65 : 0.42);
            const float w = spatialW * exp(-dZ * dZ * 2.5);
            visSum += s.x * w;
            weightSum += w;
        }
    }

    const float vis = (weightSum > 1.0e-4) ? saturate(visSum / weightSum) : 1.0;
    if (vis >= 0.996) {
        discard;
    }

    // Bilateral spatial support gate: solid surfaces (even right along straight silhouettes) match >= 3-4 of the
    // 9 half-res bilateral taps (weightSum >= 2.2 out of 5.28). Fragmented grass blades, ferns, and alpha-tested
    // twigs match only 0-2 taps, leaving raw un-denoised half-res jitter; damping AO smoothly when support is low
    // completely eliminates grass shimmering during camera movement while keeping solid contact shadows intact.
    const float bilateralSupport = smoothstep(1.15, 2.55, weightSum);

    // Thin foliage / grass-blade spike detector at full resolution (catches 1-6px wide grass blades & fronds).
    const int2 maxPx = int2(fullDims) - 1;
    const float zL  = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2(-1, 0), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zR  = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2( 1, 0), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zU  = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2( 0,-1), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zD  = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2( 0, 1), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zL2 = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2(-2, 0), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zR2 = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2( 2, 0), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zL3 = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2(-3, 0), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zR3 = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2( 3, 0), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zU2 = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2( 0,-2), int2(0, 0), maxPx), 0)).r, depthRange);
    const float zD2 = AoRawToLinearZ(depthTex.Load(int3(clamp(ipx + int2( 0, 2), int2(0, 0), maxPx), 0)).r, depthRange);

    const float spikeThresh = 0.022 * centerZ + 0.04;
    const float spikeH1 = min(zL  - centerZ, zR  - centerZ);
    const float spikeH2 = min(zL2 - centerZ, zR2 - centerZ);
    const float spikeH3 = min(zL3 - centerZ, zR3 - centerZ);
    const float spikeV1 = min(zU  - centerZ, zD  - centerZ);
    const float spikeV2 = min(zU2 - centerZ, zD2 - centerZ);
    const float spikeMag = max(max(max(spikeH1, spikeH2), spikeH3), max(spikeV1, spikeV2));
    const float thinFoliageMask = smoothstep(spikeThresh, spikeThresh * 3.0, spikeMag);

    const float2 uv = position.xy / g_push.targetSize;
    const float3 sceneCol = SampleScene(uv);

    // Gently protect blazing emissive lantern/flame cores without weakening shadows on bright stone or snow.
    const float luma = dot(sceneCol, float3(0.299, 0.587, 0.114));
    const float emissiveProtect = 1.0 - 0.28 * smoothstep(0.88, 1.02, luma);
    const float aoScale = emissiveProtect * bilateralSupport * (1.0 - thinFoliageMask * 0.94);
    const float shapedVis = pow(vis, max(strength, 0.01));
    const float effectiveVis = lerp(1.0, shapedVis, aoScale);

    // Blend multi-bounce (warm coloured crevices) with direct contact darkening for natural horizon-based occlusion depth.
    const float3 linAlbedo = min(saturate(sceneCol) * saturate(sceneCol), float3(0.42, 0.42, 0.42));
    const float3 multiBounce = AoMultiBounce(effectiveVis, linAlbedo);
    const float3 aoRgb = lerp(float3(effectiveVis, effectiveVis, effectiveVis), multiBounce, 0.62);
    return float4(max(sceneCol * aoRgb, 0.0), 1.0);
}
