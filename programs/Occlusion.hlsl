// SPDX-License-Identifier: GPL-3.0-or-later
// The occlusion programs.
//
// BlocksMain: the snapshot of the occluders. Each target texel stands for a block of 8 x 8 pixels of the world's viewport
// in the INTZ depth: it writes their near and far view depth (yards), the near one negated when the block is not one
// smooth surface, the far one 1e30 when the sky is in it. A port of scene::occlusion::BlockOf (src/occlusion/
// Occlusion.cpp), which the tests run: a plane's 1/z is affine across the screen, so a block is one surface when every
// depth lies within g_plane.x + g_plane.y * z of the surface its four corners span in 1/z.
//
// BoxVertex / BoxPixel: a box drawn in its own colour, its corners given relative to the eye (the matrix takes them to
// clip space): the verification queries (colour writes off) and the debug view.

sampler2D g_depth : register(s0);

float4 g_texel : register(c0); // x, y: 1 / depth width, 1 / depth height; z, w: the viewport's first pixel (x, y)
float4 g_range : register(c1); // x: zMin; y: 1 / (zMax - zMin); z, w: a, b of z = a / (d - b)
float4 g_size  : register(c2); // x, y: the viewport's last pixel (width - 1, height - 1)
float4 g_plane : register(c3); // x: kPlaneAbsolute; y: kPlaneRelative

static const float kSky   = 1.0e30;
static const int   kBlock = 8;

float Depth(float2 block, float x, float y)
{
    float2 pixel = min(block * kBlock + float2(x, y), g_size.xy);
    float  raw   = tex2Dlod(g_depth, float4((pixel + g_texel.zw + 0.5) * g_texel.xy, 0.0, 0.0)).r;
    float  d     = (raw - g_range.x) * g_range.y;
    if (d >= 1.0 - 1.0e-6) return kSky;
    return g_range.z / (d - g_range.w);
}

float4 BlocksMain(float2 vpos : VPOS) : COLOR0
{
    float2 block = floor(vpos + 0.25);
    float  nearZ = kSky, farZ = 0.0;
    [loop] for (int y = 0; y < kBlock; ++y)
    {
        [loop] for (int x = 0; x < kBlock; ++x)
        {
            float z = Depth(block, x, y);
            nearZ   = min(nearZ, z);
            farZ    = max(farZ, z);
        }
    }
    if (farZ >= kSky) return float4(nearZ, kSky, 0.0, 0.0);

    float last = kBlock - 1;
    float c00 = 1.0 / Depth(block, 0, 0), c10 = 1.0 / Depth(block, last, 0);
    float c01 = 1.0 / Depth(block, 0, last), c11 = 1.0 / Depth(block, last, last);
    float planar = 1.0;
    [loop] for (int v = 0; v < kBlock; ++v)
    {
        [loop] for (int u = 0; u < kBlock; ++u)
        {
            float2 t     = float2(u, v) / last;
            float  inv   = lerp(lerp(c00, c10, t.x), lerp(c01, c11, t.x), t.y);
            float  plane = inv > 0.0 ? 1.0 / inv : kSky;
            float  z     = Depth(block, u, v);
            if (abs(z - plane) > g_plane.x + g_plane.y * z) planar = 0.0;
        }
    }
    return float4(planar > 0.5 ? nearZ : -nearZ, farZ, 0.0, 0.0);
}

row_major float4x4 g_toClip : register(c0);
float4 g_color : register(c0);

float4 BoxVertex(float3 position : POSITION) : POSITION
{
    return mul(float4(position, 1.0), g_toClip);
}

float4 BoxPixel() : COLOR0
{
    return g_color;
}
