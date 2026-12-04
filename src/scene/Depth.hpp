// SPDX-License-Identifier: GPL-3.0-or-later
// The depth maths, with no client and no device: reading the client's projection, turning a depth-buffer value into
// yards, and rebuilding a view-space normal from neighbouring depths. The HLSL in programs/ is a line by line port of
// ReconstructNormal; the tests run this version on made-up depths.

#pragma once

#include <cstdint>

namespace scene
{
    /// The perspective projection the world is drawn with, as the client hands it to D3D9 (its "native" matrix, depth
    /// range 0..1), plus the depth range of the viewport the depth buffer was written under.
    ///
    /// View space is the D3D one: x right, y up, z into the screen, in yards. With d the depth-buffer value scaled back
    /// to 0..1 (d = (raw - zMin) / (zMax - zMin)):   z = a / (d - b),   x = ndcX * z / xScale,   y = ndcY * z / yScale.
    struct Projection
    {
        float xScale = 0.0f; ///< m[0][0] = 1 / (aspect * tan(fov / 2))
        float yScale = 0.0f; ///< m[1][1] = 1 / tan(fov / 2)
        float a      = 0.0f; ///< m[3][2] = -near * far / (far - near)
        float b      = 0.0f; ///< m[2][2] = far / (far - near)
        float zMin   = 0.0f; ///< the viewport's MinZ
        float zMax   = 1.0f; ///< the viewport's MaxZ
        bool  valid  = false;

        float Near() const;
        float Far() const;
    };

    /// Reads the 16 floats of a row-major D3D projection (the client's m_projNative). False, and `out` invalid, for
    /// anything that is not a finite perspective projection (an orthographic one, a zero or negative scale, a depth
    /// range that is empty).
    bool ProjectionFromMatrix(const float matrix[16], float viewportMinZ, float viewportMaxZ, Projection& out);

    /// The depth-buffer value raw (what an INTZ texture returns) as a distance along the view axis, in yards. A raw value
    /// at or past the far end of the viewport's range (the cleared buffer, the sky) answers `sky`.
    float LinearizeDepth(const Projection& p, float raw, float sky);

    /// The inverse: the depth-buffer value that a point `z` yards in front of the camera writes.
    float RawDepth(const Projection& p, float z);

    struct Vec3
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
    };

    /// The view-space position of the pixel at (u, v) in the viewport (both 0..1, v down) holding a point z yards away.
    Vec3 ViewPosition(const Projection& p, float u, float v, float z);

    /// A depth image to read neighbours from.
    struct DepthImage
    {
        const float* raw = nullptr; ///< width * height depth-buffer values, row 0 at the top
        int          width = 0, height = 0;
    };

    /// The view-space unit normal of pixel (x, y), facing the camera (its z is negative), from the depths around it. On
    /// each axis the neighbour on the side whose depth is closer to the centre's is used, so a pixel at the edge of a
    /// surface takes the normal of the surface it belongs to, not of the gap. False when the pixel is sky, or has no
    /// usable neighbour on one of the axes. A neighbour past the image counts as sky, so an edge pixel uses its inner side.
    bool ReconstructNormal(const Projection& p, const DepthImage& image, int x, int y, Vec3& normal);

    /// How the normal texture stores a unit-vector component, so the HLSL and the tests agree: v / 2 + 1/2.
    inline float EncodeUnit(float v) { return v * 0.5f + 0.5f; }
    inline float DecodeUnit(float v) { return v * 2.0f - 1.0f; }
}
