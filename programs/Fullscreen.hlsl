// SPDX-License-Identifier: GPL-3.0-or-later
// A full-target quad for the extension's own passes: positions already in clip space, texture coordinates 0..1 (v down).
// Direct3D 9 puts pixel centres half a pixel off the texel grid; the constant moves the quad back.

float4 g_halfPixel : register(c0); // x, y: 1 / target width, 1 / target height

struct VSIn
{
    float2 position : POSITION;
    float2 uv       : TEXCOORD0;
};

struct VSOut
{
    float4 position : POSITION;
    float2 uv       : TEXCOORD0;
};

VSOut main(VSIn i)
{
    VSOut o;
    o.position = float4(i.position.x - g_halfPixel.x, i.position.y + g_halfPixel.y, 0.0, 1.0);
    o.uv       = i.uv;
    return o;
}
