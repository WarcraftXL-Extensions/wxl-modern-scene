// SPDX-License-Identifier: GPL-3.0-or-later
// Pass 1 of native GTAO ("wxl-modern-scene/ao_prefilter"):
// Downsamples hardware depth to half-resolution (selecting closest non-sky sample per 2x2 block to preserve
// crisp foreground silhouettes) and reconstructs edge-aware view-space normals (best-edge 5-tap method).

#include "ao.hlsli"

float LoadLinearZ(Texture2D depthTex, int2 px, int2 maxPx, float4 depthRange)
{
    const int2 c = clamp(px, int2(0, 0), maxPx);
    return AoRawToLinearZ(depthTex.Load(int3(c, 0)).r, depthRange);
}

[numthreads(8, 8, 1)]
void CsMain(uint3 id : SV_DispatchThreadID)
{
    if (g_push.params == 0 || g_push.paramBytes < AO_PARAM_ROWS * 16u ||
        g_push.depth == NO_SLOT || g_push.buffers[0] == 0) {
        return;
    }

    const uint4 frameState = AoFrameWords(NF_STATE);
    if ((frameState.x & NF_FLAG_WORLD) == 0u) {
        return;
    }

    const float4 dimsRow = AoRow(0);
    const uint2 halfDims = uint2(dimsRow.xy + 0.5);
    const uint2 fullDims = uint2(dimsRow.zw + 0.5);
    if (id.x >= halfDims.x || id.y >= halfDims.y) {
        return;
    }

    const int2 maxPx = int2(fullDims) - 1;
    const int2 basePx = int2(id.xy * 2u);

    const float4 viewport = AoFrameRow(NF_VIEWPORT);
    const float4 depthRange = AoFrameRow(NF_DEPTH_RANGE);
    const float2 lens = float2(abs(AoFrameRow(NF_PROJ + 0u).x), abs(AoFrameRow(NF_PROJ + 1u).y));

    Texture2D depthTex = g_textures[NonUniformResourceIndex(g_push.depth & 0xFFFFu)];

    // Sort the 4 depths in the 2x2 quad (z0 <= z1 <= z2 <= z3).
    const float z00 = LoadLinearZ(depthTex, basePx + int2(0, 0), maxPx, depthRange);
    const float z10 = LoadLinearZ(depthTex, basePx + int2(1, 0), maxPx, depthRange);
    const float z01 = LoadLinearZ(depthTex, basePx + int2(0, 1), maxPx, depthRange);
    const float z11 = LoadLinearZ(depthTex, basePx + int2(1, 1), maxPx, depthRange);

    float zs[4] = { z00, z10, z01, z11 };
    int2 pxs[4] = { basePx + int2(0, 0), basePx + int2(1, 0), basePx + int2(0, 1), basePx + int2(1, 1) };

    // 4-element sorting network (5 compare-swaps).
    #define AO_SWAP(a, b) if (zs[b] < zs[a]) { float tz = zs[a]; zs[a] = zs[b]; zs[b] = tz; int2 tp = pxs[a]; pxs[a] = pxs[b]; pxs[b] = tp; }
    AO_SWAP(0, 1); AO_SWAP(2, 3);
    AO_SWAP(0, 2); AO_SWAP(1, 3);
    AO_SWAP(1, 2);
    #undef AO_SWAP

    // Anti-shimmer depth selection:
    // - On continuous solid surfaces, pick zs[1] (2nd-closest) to preserve crisp silhouettes.
    // - When a 2x2 quad straddles a sharp foreground jump with >= 2 non-sky background pixels (typical of 1-2px
    //   alpha-tested grass blades in front of terrain), pick zs[2] (background-consistent) so thin foliage blades
    //   do not pop in and out of the half-res depth buffer as flickering occluders during camera motion.
    const bool sharpSplit = (zs[2] < 2000.0) && ((zs[2] - zs[0]) > (0.08 * zs[0] + 0.12));
    uint pick = (zs[1] < 2000.0) ? 1u : 0u;
    if (sharpSplit) {
        pick = 2u;
    }
    const float bestZ = zs[pick];
    const int2 bestPx = pxs[pick];

    if (bestZ >= 2000.0) {
        AoStoreDepthNormal(g_push.buffers[0], halfDims, id.xy, float4(60000.0, 0.0, 0.0, -1.0));
        return;
    }

    // Best-edge 5-tap normal reconstruction at full resolution (zero halo across depth discontinuities).
    const float zL = LoadLinearZ(depthTex, bestPx + int2(-1, 0), maxPx, depthRange);
    const float zR = LoadLinearZ(depthTex, bestPx + int2( 1, 0), maxPx, depthRange);
    const float zU = LoadLinearZ(depthTex, bestPx + int2( 0,-1), maxPx, depthRange);
    const float zD = LoadLinearZ(depthTex, bestPx + int2( 0, 1), maxPx, depthRange);
    const float zL2 = LoadLinearZ(depthTex, bestPx + int2(-2, 0), maxPx, depthRange);
    const float zR2 = LoadLinearZ(depthTex, bestPx + int2( 2, 0), maxPx, depthRange);

    const float2 centerF = float2(bestPx) + 0.5;
    const float3 pC = AoPixelToViewPos(centerF, bestZ, viewport, lens);

    float3 dX;
    if (abs(zR - bestZ) < abs(bestZ - zL)) {
        dX = AoPixelToViewPos(centerF + float2(1.0, 0.0), zR, viewport, lens) - pC;
    } else {
        dX = pC - AoPixelToViewPos(centerF + float2(-1.0, 0.0), zL, viewport, lens);
    }

    float3 dY;
    if (abs(zU - bestZ) < abs(bestZ - zD)) {
        dY = AoPixelToViewPos(centerF + float2(0.0, -1.0), zU, viewport, lens) - pC;
    } else {
        dY = pC - AoPixelToViewPos(centerF + float2(0.0, 1.0), zD, viewport, lens);
    }

    float3 N = cross(dY, dX);
    const float nLen = length(N);
    if (nLen > 1.0e-7) {
        N /= nLen;
    } else {
        N = float3(0.0, 0.0, -1.0);
    }

    // Ensure reconstructed normal faces the camera hemisphere.
    const float3 V = normalize(-pC);
    if (dot(N, V) < 0.0) {
        N = -N;
    }

    // Surface stability encoded in length(N) in [0.25, 1.0]:
    // Thin alpha-tested grass blades / twigs stick closer than the background on BOTH opposite sides of an axis
    // (solid walls, rocks, piers, and characters jump on at most one side). Encoding stability into |N| lets
    // ao_gtao suppress both self-shimmer on foliage and flickering horizon shadows cast by grass onto the ground.
    const float spikeThresh = 0.025 * bestZ + 0.05;
    const float spikeH1 = min(zL - bestZ, zR - bestZ);
    const float spikeH2 = min(zL2 - bestZ, zR2 - bestZ);
    const float spikeV1 = min(zU - bestZ, zD - bestZ);
    const float thinSpike = smoothstep(spikeThresh, spikeThresh * 3.0, max(max(spikeH1, spikeH2), spikeV1));
    const float stability = 1.0 - thinSpike;
    const float3 packedN = N * (0.25 + 0.75 * stability);

    AoStoreDepthNormal(g_push.buffers[0], halfDims, id.xy, float4(min(bestZ, 60000.0), packedN.x, packedN.y, packedN.z));
}
