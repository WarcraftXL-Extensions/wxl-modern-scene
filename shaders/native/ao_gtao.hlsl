// SPDX-License-Identifier: GPL-3.0-or-later
// Pass 2 of native GTAO ("wxl-modern-scene/ao_gtao"):
// Half-resolution Ground-Truth Horizon-Based Ambient Occlusion (GTAO).
// Evaluates 3 rotated azimuthal slices x 5 non-linear horizon steps per side with thin-occluder falloff,
// outputting exact cosine-weighted hemisphere visibility into volume 13 (RG16F: visibility, viewZ).

#include "ao.hlsli"

// 2x2 period Bayer-interleaved rotation & radial offset: every 2x2 neighborhood spans all 4 orientations so
// Pass 3's 3x3 bilateral denoise cancels the pattern cleanly with zero low-frequency Moire or foliage crawl.
float2 SpatialNoise(uint2 px)
{
    const uint idx = ((px.y & 1u) << 1u) | (px.x & 1u);
    static const float kRot[4] = { 0.0, 0.5, 0.75, 0.25 };
    static const float kRad[4] = { 0.125, 0.625, 0.375, 0.875 };
    return float2(kRot[idx], kRad[idx]);
}

[numthreads(8, 8, 1)]
void CsMain(uint3 id : SV_DispatchThreadID)
{
    if (g_push.params == 0 || g_push.paramBytes < AO_PARAM_ROWS * 16u ||
        g_push.buffers[0] == 0 || g_push.buffers[1] == 0) {
        return;
    }

    const uint4 frameState = AoFrameWords(NF_STATE);
    if ((frameState.x & NF_FLAG_WORLD) == 0u) {
        return;
    }

    const float4 dimsRow = AoRow(0);
    const uint2 halfDims = uint2(dimsRow.xy + 0.5);
    if (id.x >= halfDims.x || id.y >= halfDims.y) {
        return;
    }

    const float4 cfg = AoRow(1);
    const float worldRadius = max(cfg.x, 0.25);
    const float fadeStart = max(cfg.z, 10.0);
    const float fadeEnd = max(cfg.w, fadeStart + 10.0);

    const float4 centerDN = AoLoadDepthNormal(g_push.buffers[0], halfDims, id.xy);
    const float viewZ = centerDN.x;

    if (viewZ >= fadeEnd + 5.0 || viewZ <= 0.05) {
        AoStoreRaw(g_push.buffers[1], halfDims, id.xy, float2(1.0, min(viewZ, 60000.0)));
        return;
    }

    const float4 viewport = AoFrameRow(NF_VIEWPORT);
    const float2 lens = float2(abs(AoFrameRow(NF_PROJ + 0u).x), abs(AoFrameRow(NF_PROJ + 1u).y));
    const float2 halfVpMin = viewport.xy * 0.5;
    const float2 halfVpMax = (viewport.xy + viewport.zw) * 0.5 - 1.0;

    // World radius projected to half-resolution pixels.
    const float projScale = viewport.w * 0.25 * lens.y;
    const float screenRadius = clamp((worldRadius * projScale) / max(viewZ, 0.25), 2.5, 52.0);
    if (screenRadius < 1.5) {
        AoStoreRaw(g_push.buffers[1], halfDims, id.xy, float2(1.0, viewZ));
        return;
    }

    const float2 centerFullPx = (float2(id.xy) + 0.5) * 2.0;
    const float3 P = AoPixelToViewPos(centerFullPx, viewZ, viewport, lens);
    const float3 V = normalize(-P);
    const float centerNLen = max(length(centerDN.yzw), 1.0e-5);
    const float3 N = centerDN.yzw / centerNLen;
    const float centerStability = saturate((centerNLen - 0.25) / 0.75);

    if (centerStability <= 0.02) {
        AoStoreRaw(g_push.buffers[1], halfDims, id.xy, float2(1.0, viewZ));
        return;
    }

    const float2 noise = SpatialNoise(id.xy);
    const float falloffMul = -1.0 / (worldRadius * worldRadius * 1.38);
    const float falloffAdd = 1.18;
    const float thinBias = 0.022 * viewZ;

    static const uint kSlices = 4u;
    static const uint kSteps = 5u;

    float visibilitySum = 0.0;

    [unroll] for (uint slice = 0u; slice < kSlices; ++slice) {
        const float phi = (float(slice) + noise.x) * (AO_PI / float(kSlices));
        const float2 omega = float2(cos(phi), sin(phi));
        // Screen-space step in half-res pixels (+Y up in view space = -Y in pixel coordinates).
        const float2 pxStepDir = float2(omega.x, -omega.y);

        // Slice plane normal and projected surface normal.
        const float3 dirVec = float3(omega.x, omega.y, 0.0);
        const float3 orthoDir = dirVec - dot(dirVec, V) * V;
        const float3 axisVec = normalize(cross(orthoDir, V));
        const float3 projN = N - axisVec * dot(N, axisVec);
        const float projNLen = max(length(projN), 1.0e-5);
        const float3 projNUnit = projN / projNLen;

        const float signN = (dot(orthoDir, projNUnit) >= 0.0) ? 1.0 : -1.0;
        const float cosN = clamp(dot(projNUnit, V), 0.0, 1.0);
        const float n = signN * AoFastAcos(cosN);

        // Initialize horizon cosines to the surface tangent planes (no occlusion).
        float maxCos1 = cos(min(n + AO_HALF_PI, AO_PI));
        float maxCos2 = cos(min(-n + AO_HALF_PI, AO_PI));

        [unroll] for (uint step = 0u; step < kSteps; ++step) {
            const float sNorm = (float(step) + 0.35 + 0.35 * noise.y) / float(kSteps);
            const float radPx = max(pow(sNorm, 1.35) * screenRadius, 1.25);

            // Positive slice side (+omega)
            {
                const float2 sampleHalf = clamp(float2(id.xy) + 0.5 + pxStepDir * radPx, halfVpMin, halfVpMax);
                const uint2 sCoord = min(uint2(sampleHalf), halfDims - 1u);
                const float4 sDN = AoLoadDepthNormal(g_push.buffers[0], halfDims, sCoord);
                const float sZ = sDN.x;
                if (sZ < 2000.0) {
                    const float sStability = saturate((length(sDN.yzw) - 0.25) / 0.75);
                    const float3 sPos = AoPixelToViewPos((float2(sCoord) + 0.5) * 2.0, sZ, viewport, lens);
                    const float3 delta = sPos - P;
                    const float dist2 = dot(delta, delta);
                    const float invLen = rsqrt(max(dist2, 1.0e-6));
                    const float horizonCos = dot(delta * invLen, V) - thinBias * invLen;
                    // Distance & thin-occluder falloff prevents dark halos behind foreground silhouettes & grass.
                    const float falloff = saturate(dist2 * falloffMul + falloffAdd);
                    const float weight = falloff * sStability * (1.0 - smoothstep(worldRadius * 1.05, worldRadius * 2.1, sqrt(dist2)));
                    maxCos1 = max(maxCos1, lerp(-1.0, horizonCos, weight));
                }
            }

            // Negative slice side (-omega)
            {
                const float2 sampleHalf = clamp(float2(id.xy) + 0.5 - pxStepDir * radPx, halfVpMin, halfVpMax);
                const uint2 sCoord = min(uint2(sampleHalf), halfDims - 1u);
                const float4 sDN = AoLoadDepthNormal(g_push.buffers[0], halfDims, sCoord);
                const float sZ = sDN.x;
                if (sZ < 2000.0) {
                    const float sStability = saturate((length(sDN.yzw) - 0.25) / 0.75);
                    const float3 sPos = AoPixelToViewPos((float2(sCoord) + 0.5) * 2.0, sZ, viewport, lens);
                    const float3 delta = sPos - P;
                    const float dist2 = dot(delta, delta);
                    const float invLen = rsqrt(max(dist2, 1.0e-6));
                    const float horizonCos = dot(delta * invLen, V) - thinBias * invLen;
                    const float falloff = saturate(dist2 * falloffMul + falloffAdd);
                    const float weight = falloff * sStability * (1.0 - smoothstep(worldRadius * 1.05, worldRadius * 2.1, sqrt(dist2)));
                    maxCos2 = max(maxCos2, lerp(-1.0, horizonCos, weight));
                }
            }
        }

        // Exact analytic horizon arc integral, clamped to the surface's visible hemisphere.
        float h1 = n + min(AoFastAcos(maxCos1) - n, AO_HALF_PI);
        float h2 = n - min(AoFastAcos(maxCos2) + n, AO_HALF_PI);

        const float i1 = 0.25 * (-cos(2.0 * h1 - n) + cosN + 2.0 * h1 * sin(n));
        const float i2 = 0.25 * (-cos(2.0 * h2 - n) + cosN + 2.0 * h2 * sin(n));
        const float sliceVis = projNLen * (i1 + i2);
        visibilitySum += saturate(sliceVis);
    }

    const float rawVis = lerp(1.0, saturate(visibilitySum / float(kSlices)), centerStability);
    const float distFade = 1.0 - smoothstep(fadeStart, fadeEnd, viewZ);
    const float finalVis = lerp(1.0, rawVis, distFade);

    AoStoreRaw(g_push.buffers[1], halfDims, id.xy, float2(finalVis, viewZ));
}
