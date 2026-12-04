// SPDX-License-Identifier: GPL-3.0-or-later
// The debug views of the Debug setting, drawn over the whole screen after the world: the depth as a grey level (near is
// white, the distance that is black is the DebugRange setting) or the normals as colours. The sky is dark blue.

sampler2D g_source : register(s0);

float4 g_range : register(c0); // x: zMin; y: 1 / (zMax - zMin); z, w: a, b of z = a / (d - b)
float4 g_scale : register(c1); // x: the distance, in yards, that is black

static const float3 kSky = float3(0.04, 0.05, 0.22);

float4 DepthMain(float2 uv : TEXCOORD0) : COLOR0
{
    float raw = tex2Dlod(g_source, float4(uv, 0.0, 0.0)).r;
    float d   = (raw - g_range.x) * g_range.y;
    if (d >= 1.0 - 1.0e-6) return float4(kSky, 1.0);
    float z = g_range.z / (d - g_range.w);
    float t = 1.0 - saturate(z / g_scale.x);
    return float4(t, t, t, 1.0);
}

float4 NormalsMain(float2 uv : TEXCOORD0) : COLOR0
{
    float4 n = tex2Dlod(g_source, float4(uv, 0.0, 0.0));
    if (n.a < 0.5) return float4(kSky, 1.0);
    return float4(n.rgb, 1.0);
}
