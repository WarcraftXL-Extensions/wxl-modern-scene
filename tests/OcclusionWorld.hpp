// SPDX-License-Identifier: GPL-3.0-or-later
// The made-up worlds of the occlusion tests: solid boxes ray cast at full resolution, the cameras that look at them, the
// snapshot of blocks the GPU pass would write, and the truth (is a box seen) the answers are held to.

#pragma once

#include "occlusion/Occlusion.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace fixture
{
    using namespace scene::occlusion;

    struct V3
    {
        double x = 0, y = 0, z = 0;
    };
    inline V3     Sub(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline V3     Cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline double Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline V3     Norm(V3 a)
    {
        const double l = std::sqrt(Dot(a, a));
        return { a.x / l, a.y / l, a.z / l };
    }

    /// D3DXMatrixLookAtLH, the world z up as the client's.
    inline void LookAt(V3 eye, V3 at, float out[16])
    {
        const V3 z = Norm(Sub(at, eye));
        const V3 x = Norm(Cross({ 0, 0, 1 }, z));
        const V3 y = Cross(z, x);
        const float m[16] = { float(x.x), float(y.x), float(z.x), 0, float(x.y), float(y.y), float(z.y), 0,
                              float(x.z), float(y.z), float(z.z), 0, float(-Dot(x, eye)), float(-Dot(y, eye)), float(-Dot(z, eye)), 1 };
        std::copy(m, m + 16, out);
    }

    /// The client's native projection: row-major, [2][3] = 1, depth 0..1.
    inline void Perspective(float fovY, float aspect, float nearZ, float farZ, float m[16])
    {
        const float t = std::tan(fovY * 0.5f);
        std::fill(m, m + 16, 0.0f);
        m[0]  = 1.0f / (aspect * t);
        m[5]  = 1.0f / t;
        m[10] = farZ / (farZ - nearZ);
        m[11] = 1.0f;
        m[14] = -nearZ * farZ / (farZ - nearZ);
    }

    struct Box
    {
        float mn[3], mx[3];
    };

    struct World
    {
        std::vector<Box> solids; ///< the occluders (opaque, drawn into the depth)
    };

    /// The ray of pixel (px, py) of a w x h screen: world direction with view z = 1 (so a hit's parameter is its depth).
    inline V3 RayOf(const Camera& c, double ndcX, double ndcY)
    {
        const double* p  = c.projection.m;
        const double  vx = (ndcX - p[8]) / p[0], vy = (ndcY - p[9]) / p[5];
        const double* r  = c.viewToWorld.m;
        return { vx * r[0] + vy * r[4] + r[8], vx * r[1] + vy * r[5] + r[9], vx * r[2] + vy * r[6] + r[10] };
    }

    /// The parameter where the ray enters the box (its depth, the ray's z being 1), or -1.
    inline double Hit(V3 o, V3 d, const Box& b, double from)
    {
        double t0 = from, t1 = 1e30;
        const double oo[3] = { o.x, o.y, o.z }, dd[3] = { d.x, d.y, d.z };
        for (int a = 0; a < 3; ++a)
        {
            if (std::fabs(dd[a]) < 1e-12)
            {
                if (oo[a] < b.mn[a] || oo[a] > b.mx[a]) return -1;
                continue;
            }
            double ta = (b.mn[a] - oo[a]) / dd[a], tb = (b.mx[a] - oo[a]) / dd[a];
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta);
            t1 = std::min(t1, tb);
            if (t0 > t1) return -1;
        }
        return t0;
    }

    inline double Cast(const World& w, const Camera& c, double ndcX, double ndcY)
    {
        const V3 o{ c.eye[0], c.eye[1], c.eye[2] };
        const V3 d = RayOf(c, ndcX, ndcY);
        double best = 1e30;
        for (const Box& b : w.solids)
        {
            const double t = Hit(o, d, b, c.nearZ);
            if (t > 0 && t < best) best = t;
        }
        return best;
    }

    constexpr uint32_t kPixelsX = 640, kPixelsY = 360, kBlock = 4;

    /// What the GPU pass writes: the near and far depth of each block of pixels, the sky as kSky.
    inline Snapshot Take(const World& w, const Camera& c, uint32_t frame)
    {
        Snapshot s;
        s.pixelsX = kPixelsX, s.pixelsY = kPixelsY, s.block = kBlock;
        s.width  = (kPixelsX + kBlock - 1) / kBlock;
        s.height = (kPixelsY + kBlock - 1) / kBlock;
        s.nearZ.assign(size_t(s.width) * s.height, kSky);
        s.farZ.assign(size_t(s.width) * s.height, 0.0f);
        std::vector<float> image(size_t(kPixelsX) * kPixelsY);
        for (uint32_t y = 0; y < kPixelsY; ++y)
            for (uint32_t x = 0; x < kPixelsX; ++x)
            {
                const double ndcX = (x + 0.5) / kPixelsX * 2 - 1, ndcY = 1 - (y + 0.5) / kPixelsY * 2;
                const double z = Cast(w, c, ndcX, ndcY);
                image[size_t(y) * kPixelsX + x] = z >= 1e29 ? kSky : float(z);
            }
        // Each block as the GPU pass makes it (a partial block at the edge repeats its last pixel, as the pass clamps).
        for (uint32_t j = 0; j < s.height; ++j)
            for (uint32_t i = 0; i < s.width; ++i)
            {
                float block[kBlock * kBlock];
                for (uint32_t y = 0; y < kBlock; ++y)
                    for (uint32_t x = 0; x < kBlock; ++x)
                    {
                        const uint32_t px = std::min(kPixelsX - 1, i * kBlock + x), py = std::min(kPixelsY - 1, j * kBlock + y);
                        block[y * kBlock + x] = image[size_t(py) * kPixelsX + px];
                    }
                const size_t at = size_t(j) * s.width + i;
                BlockOf(block, kBlock, s.nearZ[at], s.farZ[at]);
            }
        s.camera = c;
        s.frame  = frame;
        s.valid  = true;
        return s;
    }

    /// Whether any pixel of the screen sees the box before an occluder (the truth the answers are held to).
    inline bool Seen(const World& w, const Camera& c, const Box& b)
    {
        const V3 o{ c.eye[0], c.eye[1], c.eye[2] };
        // Only the pixels of the box's screen rectangle can see it (the whole screen when it reaches the camera).
        int32_t x0 = 0, x1 = int32_t(kPixelsX) - 1, y0 = 0, y1 = int32_t(kPixelsY) - 1;
        double nx0 = 1e30, nx1 = -1e30, ny0 = 1e30, ny1 = -1e30;
        bool   whole = false;
        for (int k = 0; k < 8 && !whole; ++k)
        {
            const double px = (k & 1) ? b.mx[0] : b.mn[0], py = (k & 2) ? b.mx[1] : b.mn[1], pz = (k & 4) ? b.mx[2] : b.mn[2];
            const double* m = c.worldToClip.m;
            const double cx = px * m[0] + py * m[4] + pz * m[8] + m[12], cy = px * m[1] + py * m[5] + pz * m[9] + m[13];
            const double cw = px * m[3] + py * m[7] + pz * m[11] + m[15];
            if (cw <= c.nearZ) { whole = true; break; }
            nx0 = std::min(nx0, cx / cw), nx1 = std::max(nx1, cx / cw), ny0 = std::min(ny0, cy / cw), ny1 = std::max(ny1, cy / cw);
        }
        if (!whole)
        {
            x0 = std::max<int32_t>(0, int32_t(std::floor((nx0 + 1) * 0.5 * kPixelsX)) - 1);
            x1 = std::min<int32_t>(int32_t(kPixelsX) - 1, int32_t(std::floor((nx1 + 1) * 0.5 * kPixelsX)) + 1);
            y0 = std::max<int32_t>(0, int32_t(std::floor((1 - ny1) * 0.5 * kPixelsY)) - 1);
            y1 = std::min<int32_t>(int32_t(kPixelsY) - 1, int32_t(std::floor((1 - ny0) * 0.5 * kPixelsY)) + 1);
        }
        for (int32_t y = y0; y <= y1; ++y)
            for (int32_t x = x0; x <= x1; ++x)
            {
                const double ndcX = (x + 0.5) / kPixelsX * 2 - 1, ndcY = 1 - (y + 0.5) / kPixelsY * 2;
                const V3     d    = RayOf(c, ndcX, ndcY);
                const double t    = Hit(o, d, b, c.nearZ);
                if (t < 0) continue;
                if (t <= Cast(w, c, ndcX, ndcY)) return true;
            }
        return false;
    }

    inline Camera MakeAt(V3 eye, V3 at, float fov = 1.0f)
    {
        float view[16], proj[16];
        LookAt(eye, at, view);
        Perspective(fov, float(kPixelsX) / kPixelsY, 0.3f, 1000.0f, proj);
        Camera c;
        MakeCamera(view, proj, c);
        return c;
    }

    inline Box B(double x0, double y0, double z0, double x1, double y1, double z1)
    {
        return { { float(x0), float(y0), float(z0) }, { float(x1), float(y1), float(z1) } };
    }

    /// A street: the ground, two rows of buildings, a wall across the far end; at an offset like the client's coordinates.
    inline World Street(V3 o)
    {
        World w;
        auto add = [&](double x0, double y0, double z0, double x1, double y1, double z1) {
            w.solids.push_back(B(o.x + x0, o.y + y0, o.z + z0, o.x + x1, o.y + y1, o.z + z1));
        };
        add(-500, -500, -1, 500, 500, 0);   // the ground
        for (int i = 0; i < 6; ++i)
        {
            add(20 + i * 25, 8, 0, 40 + i * 25, 30, 25);     // left row
            add(20 + i * 25, -30, 0, 40 + i * 25, -8, 18 + i * 3); // right row
        }
        add(190, -40, 0, 196, 40, 30); // the wall across the end
        add(60, 5, 0, 62, 7, 12);      // a pillar in the street
        return w;
    }

    struct Probe
    {
        Box  box;
        const char* name;
    };

    inline std::vector<Probe> Probes(V3 o)
    {
        std::vector<Probe> p;
        auto at = [&](double x0, double y0, double z0, double x1, double y1, double z1, const char* n) {
            p.push_back({ B(o.x + x0, o.y + y0, o.z + z0, o.x + x1, o.y + y1, o.z + z1), n });
        };
        at(210, -1.5, 8, 214, 1.5, 13, "behind the end wall");
        at(70, 35, 0, 80, 45, 8, "behind the left row");
        at(70, -45, 0, 80, -35, 5, "behind the right row");
        at(63, 5.5, 0, 64, 6.5, 3, "just behind the pillar");
        at(120, -3, 0, 122, 3, 3, "in the street");
        at(45, 4, 0, 47, 7, 2, "beside the left row");
        at(197, -20, 30, 199, -18, 34, "on top of the end wall");
        at(100, 31, 10, 104, 34, 14, "in the gap behind the left row");
        return p;
    }

    /// Every probe, for the camera `now` and a snapshot taken `age` frames earlier from `before`: never hidden when seen.
    inline void Hold(const World& w, const std::vector<Probe>& probes, const Camera& before, const Camera& now, uint32_t age,
              uint32_t& wrong, uint32_t& hidden, uint32_t& hideable, uint32_t& tested)
    {
        const Snapshot s = Take(w, before, 100);
        Buffer buffer;
        buffer.Build(s, now, 100 + age);
        for (const Probe& p : probes)
        {
            const Buffer::Result r = buffer.TestBox(p.box.mn, p.box.mx);
            const bool seen = Seen(w, now, p.box);
            ++tested;
            if (!seen) ++hideable;
            if (r == Buffer::Result::Hidden)
            {
                ++hidden;
                if (seen)
                {
                    ++wrong;
                    std::printf("     wrong: %s hidden while seen\n", p.name);
                }
            }
        }
    }
}
