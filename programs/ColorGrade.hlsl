// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading pass: the world's image read back and moved by one or two lookup tables (strips of N slices, N x N
// wide and N high: slice = blue, column = red, row = green), each by its weight; the same arithmetic as post/ColorGrade.cpp.
// Compiled when the extension starts (post/GradePrograms.cpp): VERTEX 1 for the vertex program (ps_3_0 needs a vertex
// shader), else the pixel program.
//
// Vertex constants: c0.xy the half pixel (1 / width, 1 / height) in clip space.
// Pixel constants: c0.x N, c0.y weight of table A (intensity applied), c0.z weight of table B (the same).
// Samplers: s0 the image, s1 table A, s2 table B (linear, clamped, no mips).

#if VERTEX

float4 HalfPixel : register(c0);

struct VertexIn
{
    float2 position : POSITION;
    float2 uv : TEXCOORD0;
};

struct VertexOut
{
    float4 position : POSITION;
    float2 uv : TEXCOORD0;
};

VertexOut main(VertexIn i)
{
    VertexOut o;
    o.position = float4(i.position.x - HalfPixel.x, i.position.y + HalfPixel.y, 0, 1);
    o.uv = i.uv;
    return o;
}

#else

float4 Params : register(c0);

sampler2D Scene : register(s0);
sampler2D LutA : register(s1);
sampler2D LutB : register(s2);

/// The table's colour for `c`: the two blue slices around it read bilinearly (pixel centres, inside the slice), mixed.
float3 Lut(sampler2D s, float3 c)
{
    float n = Params.x;
    float b = c.b * (n - 1);
    float b0 = floor(b);
    float f = b - b0;
    float b1 = min(b0 + 1, n - 1);
    float2 rg = float2(c.r * (n - 1) + 0.5, c.g * (n - 1) + 0.5);
    float2 uv0 = float2((b0 * n + rg.x) / (n * n), rg.y / n);
    float2 uv1 = float2((b1 * n + rg.x) / (n * n), rg.y / n);
    return lerp(tex2Dlod(s, float4(uv0, 0, 0)).rgb, tex2Dlod(s, float4(uv1, 0, 0)).rgb, f);
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float3 c = saturate(tex2D(Scene, uv).rgb);
    float3 o = c;
    if (Params.y > 0)
        o += (Lut(LutA, c) - c) * Params.y;
    if (Params.z > 0)
        o += (Lut(LutB, c) - c) * Params.z;
    return float4(saturate(o), 1);
}

#endif
