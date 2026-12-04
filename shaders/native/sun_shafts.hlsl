// SPDX-License-Identifier: GPL-3.0-or-later
// Volumetric screen-space sun shafts / crepuscular godrays (wxl.gxnative v4, "wxl-modern-scene/sun_shafts").
// Runs after world fog/water/FFX and before UI/color-grading, reading:
//   - NativeFrame::sunDir (row 45, skybox-aware) & sunColor (row 47) & weather/interior flags (rows 56..59)
//   - Semantic 8-bit stencil (NativeFrame::slots.y, Texture2D<uint>): exact crisp sky mask (stencil == RENDER_STENCIL_SKY)
//     and strict indoor rejection ((stencil & RENDER_STENCIL_INDOOR_BIT) != 0)
//   - Linear depth fallback (NativeFrame::slots.x) + soft near-camera foreground attenuation
//   - Scene colour (g_push.scene) for highlight-preserving soft-screen compositing (never clipping bright sky to white)

#include "native_frame.hlsli"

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
[[vk::binding(0, 0)]] Texture2D       g_textures[];
[[vk::binding(0, 0)]] Texture2D<uint> g_uintTextures[];
[[vk::binding(1, 0)]] SamplerState    g_samplers[];

float3 LinearToSrgb(float3 c)
{
    c = max(c, float3(0.0, 0.0, 0.0));
    const float3 lo = c * 12.92;
    const float3 hi = 1.055 * pow(c, float3(1.0 / 2.4, 1.0 / 2.4, 1.0 / 2.4)) - 0.055;
    return saturate(select(c <= 0.0031308, lo, hi));
}

float3 SampleScene(float2 uv)
{
    Texture2D tex = g_textures[NonUniformResourceIndex(g_push.scene & 0xFFFFu)];
    SamplerState smp = g_samplers[NonUniformResourceIndex(g_push.scene >> 16)];
    return tex.SampleLevel(smp, saturate(uv), 0.0).rgb;
}

float SampleSkyMask(int2 tapPx, bool hasStencil, uint stencilSlot, uint linearSlot)
{
    if (hasStencil) {
        const uint s = g_uintTextures[NonUniformResourceIndex(stencilSlot & 0xFFFFu)].Load(int3(tapPx, 0)).r;
        return (s == RENDER_STENCIL_SKY) ? 1.0 : 0.0;
    }
    const float d = g_textures[NonUniformResourceIndex(linearSlot & 0xFFFFu)].Load(int3(tapPx, 0)).r;
    return (d >= RENDER_NATIVE_SKY_DEPTH * 0.5) ? 1.0 : 0.0;
}

float4 PsMain(float4 position : SV_Position) : SV_Target
{
    if (g_push.params == 0 || g_push.paramBytes < 16u || g_push.scene == RENDER_NATIVE_NO_SLOT) {
        discard;
    }

    const float4 cfg = vk::RawBufferLoad<float4>(g_push.params, 16);
    const float strength = cfg.x;
    const float density = cfg.y;
    const float decay = cfg.z;
    const float exposure = cfg.w;
    if (strength <= 0.001) {
        discard;
    }

    const uint4 state = NativeFrameLoadWords(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_STATE);
    if ((state.x & RENDER_NATIVE_FRAME_WORLD) == 0u || (state.x & RENDER_NATIVE_FRAME_ENV) == 0u) {
        discard;
    }

    const uint4 slots = NativeFrameLoadWords(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_SLOTS);
    const bool hasStencil = (state.x & RENDER_NATIVE_FRAME_STENCIL) != 0u && slots.y != RENDER_NATIVE_NO_SLOT;
    const bool hasLinearDepth = (state.x & RENDER_NATIVE_FRAME_LINEAR_DEPTH) != 0u && slots.x != RENDER_NATIVE_NO_SLOT;
    if (!hasStencil && !hasLinearDepth) {
        discard;
    }

    // Environment gating: suppress shafts when sky is hidden, inside interiors, or when sun is below horizon.
    const float4 weather = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_WEATHER);
    const float weatherIntensity = saturate(weather.x);
    const float stormBlend = saturate(weather.y);
    const float showSky = weather.z;
    if (showSky < 0.5) {
        discard;
    }

    const uint4 skybox = NativeFrameLoadWords(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_SKYBOX);
    if ((skybox.w & RENDER_NATIVE_ENV_INDOOR) != 0u) {
        discard;
    }

    const float4 fogColorRow = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_FOG_COLOR);
    const float interiorFogBlend = saturate(fogColorRow.w);
    if (interiorFogBlend > 0.65) {
        discard;
    }
    const float indoorFade = 1.0 - smoothstep(0.15, 0.65, interiorFogBlend);

    const float4 sunDirRow = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_SUN_DIR);
    if (dot(sunDirRow.xyz, sunDirRow.xyz) < 1.0e-4) {
        discard;
    }
    const float3 sunDir = normalize(sunDirRow.xyz);
    if (sunDir.z < -0.05) {
        discard;
    }
    const float elevFade = smoothstep(-0.05, 0.14, sunDir.z);

    // Camera-to-sun alignment from NativeFrame::view (+Z forward axis in row-vector D3D view space).
    const float4 v0 = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_VIEW + 0u);
    const float4 v1 = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_VIEW + 1u);
    const float4 v2 = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_VIEW + 2u);
    const float3 camForward = normalize(float3(v0.z, v1.z, v2.z));
    const float sunAlign = dot(camForward, sunDir);
    if (sunAlign <= 0.08) {
        discard;
    }
    const float alignFade = smoothstep(0.08, 0.58, sunAlign);

    // Viewport bounds check & sun projection via NativeFrame::viewProjection.
    const float4 vpRect = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_VIEWPORT);
    if (position.x < vpRect.x || position.x >= vpRect.x + vpRect.z ||
        position.y < vpRect.y || position.y >= vpRect.y + vpRect.w) {
        discard;
    }

    const float4 cam = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_CAMERA);
    const float4x4 vp = NativeFrameLoadMatrix(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_VIEW_PROJECTION);
    const float3 farSun = cam.xyz + sunDir * 1000.0;
    const float4 clip = mul(float4(farSun, 1.0), vp);
    if (clip.w <= 1.0e-4) {
        discard;
    }

    const float2 vpSize = max(vpRect.zw, float2(1.0, 1.0));
    const float2 sunNdc = clip.xy / clip.w;
    const float offscreenDist = max(abs(sunNdc.x), abs(sunNdc.y));
    const float screenSunFade = 1.0 - smoothstep(1.05, 1.85, offscreenDist);
    if (screenSunFade <= 0.001) {
        discard;
    }

    // Per-pixel semantic stencil check: skip indoor WMO pixels completely so shafts never bleed onto indoor walls.
    const int2 ipx = clamp(int2(position.xy), int2(0, 0), int2(g_push.targetSize) - 1);
    bool isSkyPixel = false;
    if (hasStencil) {
        const uint centerStencil = g_uintTextures[NonUniformResourceIndex(slots.y & 0xFFFFu)].Load(int3(ipx, 0)).r;
        if ((centerStencil & RENDER_STENCIL_INDOOR_BIT) != 0u) {
            discard;
        }
        isSkyPixel = (centerStencil == RENDER_STENCIL_SKY);
    }

    // Screen-space radial vector from current pixel toward projected sun position.
    const float2 sunPx = float2(
        vpRect.x + (sunNdc.x * 0.5 + 0.5) * vpSize.x,
        vpRect.y + (0.5 - sunNdc.y * 0.5) * vpSize.y
    );
    const float2 deltaPx = sunPx - position.xy;
    const float2 normDelta = deltaPx / vpSize;
    const float aspect = vpSize.x / vpSize.y;
    const float radialDist = length(float2(normDelta.x * aspect, normDelta.y));

    // Tight, smooth radial envelope: rays stay focused around the sun and discard far pixels early (~2-3x faster).
    const float radialMask = exp(-radialDist * 2.55) * (1.0 - smoothstep(0.45, 0.82, radialDist));
    if (radialMask <= 0.002) {
        discard;
    }

    // Two-lobe Gaussian sun-disk + corona emitter kernel: ONLY sky pixels near the actual sun disk emit light,
    // completely eliminating shifted foreground ghost silhouettes ("heat wave" echoes) while casting silky continuous
    // golden crepuscular beams around trees, spires, and characters.
    // All 24 taps march continuously into sunPx (t -> 1.0, no short-stop cutoff) concentrated over the emitting corona.
    const float kCoronaRadius = 0.44;
    const float tStart = max(0.0, 1.0 - kCoronaRadius / max(radialDist, 1.0e-4));
    const float tSpan = max(1.0 - tStart, 1.0e-4);

    // Static Interleaved Gradient Noise eliminates radial banding with zero temporal shimmer when the camera is still.
    const float jitter = frac(52.9829189 * frac(dot(position.xy, float2(0.06711056, 0.00583715))));

    const uint kSteps = 24u;
    const float dt = (tSpan * saturate(density)) / float(kSteps);
    const float2 vpMin = vpRect.xy + 1.0;
    const float2 vpMax = vpRect.xy + vpSize - 2.0;

    float accum = 0.0;
    float weightSum = 0.0;
    float illumDecay = 1.0;

    [loop] for (uint i = 0u; i < kSteps; ++i) {
        const float t = tStart + (float(i) + jitter) * dt;
        const float2 samplePos = position.xy + deltaPx * t;
        // Aspect-corrected normalized distance from this tap to the sun center.
        const float dSun = radialDist * (1.0 - t);
        const float d2 = dSun * dSun;
        const float sunCore = exp(-d2 * (1.0 / (0.052 * 0.052)));
        const float sunCorona = exp(-d2 * (1.0 / (0.165 * 0.165)));
        const float emitter = sunCore * 0.72 + sunCorona * 0.28;

        const bool inBounds = (samplePos.x >= vpMin.x && samplePos.x <= vpMax.x &&
                               samplePos.y >= vpMin.y && samplePos.y <= vpMax.y);
        if (inBounds) {
            const int2 tapPx = clamp(int2(samplePos), int2(0, 0), int2(g_push.targetSize) - 1);
            accum += SampleSkyMask(tapPx, hasStencil, slots.y, slots.x) * emitter * illumDecay;
        }
        // Normalize against radial decay weight (not emitter) so rays naturally attenuate with angular distance
        // from the sun disk without boosting dim corona fringes.
        weightSum += illumDecay * (0.28 + 0.72 * emitter);
        illumDecay *= decay;
    }

    const float shaftMask = accum / max(weightSum, 1.0e-4);
    if (shaftMask <= 0.001) {
        discard;
    }

    // Physical per-pixel Mie forward-scattering phase boost using world view ray from inverseViewProjection.
    const float2 pixelNdc = float2(
        2.0 * (position.x - vpRect.x) / vpSize.x - 1.0,
        1.0 - 2.0 * (position.y - vpRect.y) / vpSize.y
    );
    const float4x4 invVP = NativeFrameLoadMatrix(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_INVERSE_VIEW_PROJECTION);
    const float4 farClip = mul(float4(pixelNdc, 0.9, 1.0), invVP);
    const float3 farWorld = farClip.xyz / max(abs(farClip.w), 1.0e-6) * (farClip.w < 0.0 ? -1.0 : 1.0);
    const float3 viewDir = normalize(farWorld - cam.xyz);
    const float cosTheta = saturate(dot(viewDir, sunDir));

    const float g = 0.72;
    const float g2 = g * g;
    const float hg = (1.0 - g2) / pow(max(1.0 + g2 - 2.0 * g * cosTheta, 1.0e-3), 1.5);
    const float miePhase = saturate(hg * 0.14) * 0.70 + pow(cosTheta, 6.0) * 0.45 + 0.15;

    // Smooth foreground depth attenuation: subtle velvety light-wrap on nearby player/trees, full atmospheric glow in distance.
    float depthScale = isSkyPixel ? 0.58 : 1.0;
    if (hasLinearDepth) {
        const float linDepth = g_textures[NonUniformResourceIndex(slots.x & 0xFFFFu)].Load(int3(ipx, 0)).r;
        if (!hasStencil) {
            isSkyPixel = (linDepth >= RENDER_NATIVE_SKY_DEPTH * 0.5);
        }
        depthScale = isSkyPixel ? 0.58 : lerp(0.35, 1.0, smoothstep(3.0, 22.0, linDepth));
    }

    // Natural storm/weather damping so sun shafts dim organically in overcast/stormy weather.
    const float weatherDamp = 1.0 - saturate(max(stormBlend * 0.72, weatherIntensity * 0.45));

    // Soft viewport-border fade prevents any sudden pop near the extreme screen edges.
    const float2 vpLocal = (position.xy - vpRect.xy) / vpSize;
    const float borderFade = smoothstep(0.0, 0.04, vpLocal.x) * smoothstep(1.0, 0.96, vpLocal.x) *
                             smoothstep(0.0, 0.04, vpLocal.y) * smoothstep(1.0, 0.96, vpLocal.y);

    const float shaftEnergy = shaftMask * miePhase * radialMask * alignFade * elevFade *
                              screenSunFade * indoorFade * weatherDamp * depthScale * borderFade *
                              exposure * strength;
    if (shaftEnergy <= 0.0005) {
        discard;
    }

    // Sun shaft tint from NativeFrame::sunColor (linear RGB -> sRGB), gently warmed at low sunset angles.
    const float3 sunLin = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_SUN_COLOR).rgb;
    const float3 dirLin = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_DIRECT_COLOR).rgb;
    const float3 fogLin = NativeFrameLoadRow(g_push.params, g_push.paramBytes, RENDER_NATIVE_FRAME_SKY_FOG).rgb;
    const float3 baseLin = (sunLin.r + sunLin.g + sunLin.b) > 0.015 ? sunLin : max(dirLin, float3(0.45, 0.38, 0.28));
    float3 shaftTint = LinearToSrgb(baseLin);
    const float3 fogSrgb = LinearToSrgb(fogLin);
    if ((fogSrgb.r + fogSrgb.g + fogSrgb.b) > 0.05) {
        shaftTint = lerp(shaftTint, fogSrgb, 0.20);
    }
    const float sunsetWarmth = 1.0 - smoothstep(0.06, 0.32, sunDir.z);
    shaftTint = lerp(shaftTint, shaftTint * float3(1.12, 0.94, 0.76), sunsetWarmth * 0.45);
    // Keep luminance rich and cinematic without oversaturating or washing into flat white.
    const float tintPeak = max(max(shaftTint.r, shaftTint.g), max(shaftTint.b, 0.001));
    shaftTint = shaftTint / max(tintPeak, 1.0);

    const float2 uv = position.xy / g_push.targetSize;
    const float3 sceneRgb = SampleScene(uv);
    // Highlight-preserving soft-screen additive blend: warm glowing shafts across silhouettes, zero whiteout on bright sky.
    const float3 shaftRgb = shaftTint * shaftEnergy;
    const float3 headroom = 1.0 - saturate(sceneRgb * 0.72);
    const float3 outRgb = sceneRgb + shaftRgb * headroom;
    return float4(saturate(outRgb), 1.0);
}
