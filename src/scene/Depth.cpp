// SPDX-License-Identifier: GPL-3.0-or-later

#include "scene/Depth.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace scene
{
    namespace
    {
        bool Finite(float v) { return std::isfinite(v); }

        /// Beyond this a depth is the cleared buffer, not geometry.
        constexpr float kSkyMargin = 1.0e-6f;

        float Clamp01(float v) { return std::min(1.0f, std::max(0.0f, v)); }

        struct Sample
        {
            float z;
            bool  sky;
        };

        Sample Read(const Projection& p, const DepthImage& image, int x, int y)
        {
            if (x < 0 || y < 0 || x >= image.width || y >= image.height) return { 0.0f, true }; // past the image: unusable
            const float raw = image.raw[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)];
            const float d   = (raw - p.zMin) / (p.zMax - p.zMin);
            if (!(d < 1.0f - kSkyMargin)) return { 0.0f, true };
            return { LinearizeDepth(p, raw, 0.0f), false };
        }

        Vec3 Position(const Projection& p, const DepthImage& image, int x, int y, float z)
        {
            return ViewPosition(p, (static_cast<float>(x) + 0.5f) / static_cast<float>(image.width),
                                (static_cast<float>(y) + 0.5f) / static_cast<float>(image.height), z);
        }

        Vec3  Sub(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
        Vec3  Cross(Vec3 a, Vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
        float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    }

    float Projection::Near() const
    {
        return valid ? a / (0.0f - b) : 0.0f;
    }

    float Projection::Far() const
    {
        return valid ? a / (1.0f - b) : 0.0f;
    }

    bool ProjectionFromMatrix(const float m[16], float viewportMinZ, float viewportMaxZ, Projection& out)
    {
        out = Projection{};
        for (int i = 0; i < 16; ++i)
            if (!Finite(m[i])) return false;
        if (!Finite(viewportMinZ) || !Finite(viewportMaxZ) || !(viewportMaxZ > viewportMinZ)) return false;
        // m[11] is the w row's z coefficient: 1 for a perspective projection, 0 for an orthographic one.
        if (std::fabs(m[11] - 1.0f) > 1.0e-3f) return false;
        if (!(m[0] > 0.0f) || !(m[5] > 0.0f)) return false;
        // far / (far - near) is above 1 and the offset below 0 for 0 < near < far.
        if (!(m[10] > 1.0f) || !(m[14] < 0.0f)) return false;
        out.xScale = m[0];
        out.yScale = m[5];
        out.b      = m[10];
        out.a      = m[14];
        out.zMin   = viewportMinZ;
        out.zMax   = viewportMaxZ;
        out.valid  = true;
        return true;
    }

    float LinearizeDepth(const Projection& p, float raw, float sky)
    {
        if (!p.valid) return sky;
        const float d = (raw - p.zMin) / (p.zMax - p.zMin);
        if (!(d < 1.0f - kSkyMargin)) return sky;
        const float denominator = d - p.b;
        if (!(denominator < 0.0f)) return sky;
        return p.a / denominator;
    }

    float RawDepth(const Projection& p, float z)
    {
        const float d = p.b + p.a / z;
        return p.zMin + Clamp01(d) * (p.zMax - p.zMin);
    }

    Vec3 ViewPosition(const Projection& p, float u, float v, float z)
    {
        const float ndcX = u * 2.0f - 1.0f;
        const float ndcY = 1.0f - v * 2.0f;
        return { ndcX * z / p.xScale, ndcY * z / p.yScale, z };
    }

    bool ReconstructNormal(const Projection& p, const DepthImage& image, int x, int y, Vec3& normal)
    {
        if (!p.valid || !image.raw || image.width < 1 || image.height < 1) return false;
        const Sample centre = Read(p, image, x, y);
        if (centre.sky) return false;
        const Vec3 c = Position(p, image, x, y, centre.z);

        // The neighbour on each side, and how far its depth is from the centre's (infinite for the sky).
        const Sample left  = Read(p, image, x - 1, y);
        const Sample right = Read(p, image, x + 1, y);
        const Sample up    = Read(p, image, x, y - 1);
        const Sample down  = Read(p, image, x, y + 1);
        const float  inf   = std::numeric_limits<float>::infinity();
        const float  dl    = left.sky ? inf : std::fabs(left.z - centre.z);
        const float  dr    = right.sky ? inf : std::fabs(right.z - centre.z);
        const float  du    = up.sky ? inf : std::fabs(up.z - centre.z);
        const float  dd    = down.sky ? inf : std::fabs(down.z - centre.z);
        if (dl == inf && dr == inf) return false;
        if (du == inf && dd == inf) return false;

        // A step across the screen to the right (+x) and one up (+y), each from the side that stays on the surface.
        const Vec3 across = dr <= dl ? Sub(Position(p, image, x + 1, y, right.z), c) : Sub(c, Position(p, image, x - 1, y, left.z));
        const Vec3 rise   = du <= dd ? Sub(Position(p, image, x, y - 1, up.z), c) : Sub(c, Position(p, image, x, y + 1, down.z));

        Vec3        n      = Cross(across, rise);
        const float length = std::sqrt(Dot(n, n));
        if (!(length > 0.0f) || !Finite(length)) return false;
        n = { n.x / length, n.y / length, n.z / length };
        if (Dot(n, c) > 0.0f) n = { -n.x, -n.y, -n.z }; // face the camera, which is at the origin
        normal = n;
        return true;
    }
}
