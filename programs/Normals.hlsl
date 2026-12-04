// SPDX-License-Identifier: GPL-3.0-or-later
// View-space normals from the depth texture: a line by line port of scene::ReconstructNormal (src/scene/Depth.cpp), which
// the tests run on made-up depths. On each axis the neighbour whose depth is closer to the centre's is used, so a pixel
// at the edge of a surface takes the normal of its own surface.
//
// Output: rgb = normal / 2 + 1/2 (unit vector facing the camera), a = 1; the sky and the pixels without a usable
// neighbour write 0 in all four channels.

sampler2D g_depth : register(s0); // INTZ: .r is the raw depth-buffer value

float4 g_texel  : register(c0); // x, y: 1 / depth width, 1 / depth height
float4 g_proj   : register(c1); // x, y: xScale, yScale; z, w: a, b of z = a / (d - b)
float4 g_range  : register(c2); // x: zMin; y: 1 / (zMax - zMin)
float4 g_window : register(c3); // x, y: u0, v0 of the world's viewport; z, w: 1 / (u1 - u0), 1 / (v1 - v0)

static const float kSkyMargin = 1.0e-6;
static const float kInfinity  = 1.0e30;

struct Tap
{
    float z;
    float valid;
};

Tap Fetch(float2 uv)
{
    Tap tap;
    tap.z     = 0.0;
    tap.valid = 0.0;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) return tap; // past the image: unusable
    float raw = tex2Dlod(g_depth, float4(uv, 0.0, 0.0)).r;
    float d   = (raw - g_range.x) * g_range.y;
    if (d >= 1.0 - kSkyMargin) return tap; // the cleared buffer
    float denominator = d - g_proj.w;
    if (denominator >= 0.0) return tap;
    tap.z     = g_proj.z / denominator;
    tap.valid = 1.0;
    return tap;
}

float3 ViewPosition(float2 uv, float z)
{
    float2 local = (uv - g_window.xy) * g_window.zw;
    return float3((local.x * 2.0 - 1.0) * z / g_proj.x, (1.0 - local.y * 2.0) * z / g_proj.y, z);
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float4 none = float4(0.0, 0.0, 0.0, 0.0);

    Tap centre = Fetch(uv);
    if (centre.valid < 0.5) return none;
    float3 c = ViewPosition(uv, centre.z);

    float2 ex = float2(g_texel.x, 0.0);
    float2 ey = float2(0.0, g_texel.y);
    Tap left  = Fetch(uv - ex);
    Tap right = Fetch(uv + ex);
    Tap up    = Fetch(uv - ey);
    Tap down  = Fetch(uv + ey);

    float dl = left.valid  > 0.5 ? abs(left.z  - centre.z) : kInfinity;
    float dr = right.valid > 0.5 ? abs(right.z - centre.z) : kInfinity;
    float du = up.valid    > 0.5 ? abs(up.z    - centre.z) : kInfinity;
    float dd = down.valid  > 0.5 ? abs(down.z  - centre.z) : kInfinity;
    if (dl >= kInfinity && dr >= kInfinity) return none;
    if (du >= kInfinity && dd >= kInfinity) return none;

    float3 across = dr <= dl ? ViewPosition(uv + ex, right.z) - c : c - ViewPosition(uv - ex, left.z);
    float3 rise   = du <= dd ? ViewPosition(uv - ey, up.z) - c : c - ViewPosition(uv + ey, down.z);

    float3 n      = cross(across, rise);
    float  length2 = dot(n, n);
    if (length2 <= 0.0) return none;
    n = n * rsqrt(length2);
    if (dot(n, c) > 0.0) n = -n; // face the camera, which is at the origin
    return float4(n * 0.5 + 0.5, 1.0);
}
