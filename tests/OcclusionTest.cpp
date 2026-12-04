// SPDX-License-Identifier: GPL-3.0-or-later
// The occlusion from an earlier frame's depth, on made-up worlds of solid boxes ray cast at full resolution: the camera,
// the snapshot of blocks, its reprojection into a camera that moved, turned, jumped or aged, and the box test, held to
// the rule that a box seen in the current frame is never called hidden. Then the verifier's bookkeeping on a stand-in
// for the device.

#include "occlusion/Occlusion.hpp"
#include "occlusion/Verify.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <windows.h>
#include <map>
#include <vector>

using namespace scene::occlusion;

namespace
{
    int g_failures = 0;

    void Check(bool ok, const char* what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) ++g_failures;
    }

    struct V3
    {
        double x = 0, y = 0, z = 0;
    };
    V3     Sub(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    V3     Cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    double Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V3     Norm(V3 a)
    {
        const double l = std::sqrt(Dot(a, a));
        return { a.x / l, a.y / l, a.z / l };
    }

    /// D3DXMatrixLookAtLH, the world z up as the client's.
    void LookAt(V3 eye, V3 at, float out[16])
    {
        const V3 z = Norm(Sub(at, eye));
        const V3 x = Norm(Cross({ 0, 0, 1 }, z));
        const V3 y = Cross(z, x);
        const float m[16] = { float(x.x), float(y.x), float(z.x), 0, float(x.y), float(y.y), float(z.y), 0,
                              float(x.z), float(y.z), float(z.z), 0, float(-Dot(x, eye)), float(-Dot(y, eye)), float(-Dot(z, eye)), 1 };
        std::copy(m, m + 16, out);
    }

    /// The client's native projection: row-major, [2][3] = 1, depth 0..1.
    void Perspective(float fovY, float aspect, float nearZ, float farZ, float m[16])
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
    V3 RayOf(const Camera& c, double ndcX, double ndcY)
    {
        const double* p  = c.projection.m;
        const double  vx = (ndcX - p[8]) / p[0], vy = (ndcY - p[9]) / p[5];
        const double* r  = c.viewToWorld.m;
        return { vx * r[0] + vy * r[4] + r[8], vx * r[1] + vy * r[5] + r[9], vx * r[2] + vy * r[6] + r[10] };
    }

    /// The parameter where the ray enters the box (its depth, the ray's z being 1), or -1.
    double Hit(V3 o, V3 d, const Box& b, double from)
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

    double Cast(const World& w, const Camera& c, double ndcX, double ndcY)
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
    Snapshot Take(const World& w, const Camera& c, uint32_t frame)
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
    bool Seen(const World& w, const Camera& c, const Box& b)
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

    Camera MakeAt(V3 eye, V3 at, float fov = 1.0f)
    {
        float view[16], proj[16];
        LookAt(eye, at, view);
        Perspective(fov, float(kPixelsX) / kPixelsY, 0.3f, 1000.0f, proj);
        Camera c;
        MakeCamera(view, proj, c);
        return c;
    }

    Box B(double x0, double y0, double z0, double x1, double y1, double z1)
    {
        return { { float(x0), float(y0), float(z0) }, { float(x1), float(y1), float(z1) } };
    }

    /// A street: the ground, two rows of buildings, a wall across the far end; at an offset like the client's coordinates.
    World Street(V3 o)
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

    std::vector<Probe> Probes(V3 o)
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
    void Hold(const World& w, const std::vector<Probe>& probes, const Camera& before, const Camera& now, uint32_t age,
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

int main()
{
    const V3 origin{ -8123.5, 2311.25, 47.0 }; // world coordinates the size of the client's
    const World world = Street(origin);
    const std::vector<Probe> probes = Probes(origin);
    auto P = [&](double x, double y, double z) { return V3{ origin.x + x, origin.y + y, origin.z + z }; };

    // The camera.
    {
        Camera c = MakeAt(P(0, 0, 2), P(100, 0, 2));
        Check(c.valid, "a perspective camera is made");
        Check(std::fabs(c.eye[0] - (origin.x)) < 1e-3 && std::fabs(c.eye[2] - (origin.z + 2)) < 1e-3, "its eye is the look-at's");
        Check(std::fabs(c.nearZ - 0.3f) < 1e-4f, "its near plane is the projection's");
        float view[16], ortho[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.01f, 0, 0, 0, 0, 1 };
        LookAt(P(0, 0, 2), P(100, 0, 2), view);
        Camera o;
        Check(!MakeCamera(view, ortho, o), "an orthographic projection is refused");
        float bad[16];
        std::fill(bad, bad + 16, 0.0f);
        Check(!MakeCamera(bad, ortho, o), "a view that cannot be inverted is refused");
    }

    // A still camera: what is behind is hidden, what is in front or beside is not.
    {
        const Camera c = MakeAt(P(0, 0, 2), P(100, 0, 2));
        const Snapshot s = Take(world, c, 10);
        Buffer buffer;
        Check(buffer.Build(s, c, 11), "a buffer is built from last frame's snapshot");
        Check(buffer.Occluding() > 0, "some texels occlude");
        uint32_t hidden = 0, hideable = 0, wrong = 0;
        for (const Probe& p : probes)
        {
            const bool h = buffer.TestBox(p.box.mn, p.box.mx) == Buffer::Result::Hidden;
            const bool seen = Seen(world, c, p.box);
            hidden += h, hideable += !seen, wrong += h && seen;
            std::printf("     %-34s %s, %s\n", p.name, seen ? "seen" : "not seen", h ? "hidden" : "drawn");
        }
        Check(wrong == 0, "a still camera: nothing seen is called hidden");
        Check(hidden >= 3, "a still camera: the boxes behind the wall and the rows are hidden");
        const Box street = B(origin.x + 120, origin.y - 3, origin.z, origin.x + 122, origin.y + 3, origin.z + 3);
        Check(buffer.TestBox(street.mn, street.mx) == Buffer::Result::Visible, "a box in the open street is not hidden");
        const Box around = B(origin.x - 1, origin.y - 1, origin.z + 1, origin.x + 1, origin.y + 1, origin.z + 3);
        Check(buffer.TestBox(around.mn, around.mx) == Buffer::Result::Near, "a box around the camera reaches the near plane");
        const Box behind = B(origin.x - 50, origin.y - 1, origin.z, origin.x - 40, origin.y + 1, origin.z + 3);
        Check(buffer.TestBox(behind.mn, behind.mx) != Buffer::Result::Hidden, "a box behind the camera is never hidden");
        const Box aside = B(origin.x + 10, origin.y + 300, origin.z, origin.x + 12, origin.y + 302, origin.z + 3);
        Check(buffer.TestBox(aside.mn, aside.mx) == Buffer::Result::Outside, "a box off the screen is outside");
    }

    // Moving cameras: strafing past the pillar and the end of the rows, walking forward and back, turning fast, rising;
    // the snapshot one to four frames old. A box uncovered by the movement is drawn in the very frame it shows.
    {
        uint32_t wrong = 0, hidden = 0, hideable = 0, tested = 0;
        struct Path
        {
            V3 from, to, lookFrom, lookTo;
            const char* name;
        };
        const Path paths[] = {
            { P(0, 0, 2), P(0, 6, 2), P(100, 0, 2), P(100, 6, 2), "strafing left" },
            { P(50, -4, 2), P(50, 4, 2), P(70, -4, 2), P(70, 4, 2), "strafing past the pillar" },
            { P(0, 0, 2), P(30, 0, 2), P(100, 0, 2), P(130, 0, 2), "walking forward" },
            { P(30, 0, 2), P(0, 0, 2), P(130, 0, 2), P(100, 0, 2), "walking back" },
            { P(0, 0, 2), P(0, 0, 2), P(100, -60, 2), P(100, 60, 2), "turning fast" },
            { P(0, 0, 2), P(0, 0, 30), P(100, 0, 2), P(100, 0, 10), "rising over the roofs" },
            { P(170, -30, 3), P(185, 30, 3), P(250, 0, 3), P(250, 10, 3), "sliding along the end wall" },
        };
        for (const Path& path : paths)
        {
            uint32_t pathWrong = 0;
            for (int step = 0; step < 6; ++step)
                for (uint32_t age = 1; age <= 4; ++age)
                {
                    auto lerp = [](V3 a, V3 b, double t) { return V3{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }; };
                    const double t0 = step / 6.0, t1 = std::min(1.0, t0 + age * 0.06);
                    const Camera before = MakeAt(lerp(path.from, path.to, t0), lerp(path.lookFrom, path.lookTo, t0));
                    const Camera now    = MakeAt(lerp(path.from, path.to, t1), lerp(path.lookFrom, path.lookTo, t1));
                    const uint32_t w0 = wrong;
                    Hold(world, probes, before, now, age, wrong, hidden, hideable, tested);
                    pathWrong += wrong - w0;
                }
            char text[128];
            std::snprintf(text, sizeof text, "%s: nothing seen is called hidden", path.name);
            Check(pathWrong == 0, text);
        }
        std::printf("     moving: %u tests, %u not seen, %u of them hidden, %u wrong\n", tested, hideable, hidden, wrong);
        Check(hidden > 0, "moving: boxes are still hidden while the camera moves");
    }

    // Random cameras in the street (a step of up to 1.5 yards and a turn of up to 0.3 radian between the snapshot and
    // now, as fast running and turning over a few frames) and random boxes of every size around the rows.
    {
        uint32_t seed = 12345;
        auto rnd = [&](double a, double b) {
            seed = seed * 1664525u + 1013904223u;
            return a + (b - a) * ((seed >> 8) & 0xFFFFFF) / double(0x1000000);
        };
        uint32_t wrong = 0, hidden = 0, hideable = 0, tested = 0;
        for (int trial = 0; trial < 40; ++trial)
        {
            const V3     eye  = P(rnd(-10, 150), rnd(-6, 6), rnd(1.5, 12));
            const double yaw  = rnd(-0.8, 0.8), pitch = rnd(-0.2, 0.15);
            const V3     look = { eye.x + std::cos(yaw) * 100, eye.y + std::sin(yaw) * 100, eye.z + pitch * 100 };
            const V3     eye2 = { eye.x + rnd(-1.5, 1.5), eye.y + rnd(-1.5, 1.5), eye.z + rnd(-0.5, 0.5) };
            const double yaw2 = yaw + rnd(-0.3, 0.3);
            const V3     look2 = { eye2.x + std::cos(yaw2) * 100, eye2.y + std::sin(yaw2) * 100, eye2.z + pitch * 100 };
            const Camera before = MakeAt(eye, look), now = MakeAt(eye2, look2);
            std::vector<Probe> boxes;
            for (int k = 0; k < 60; ++k)
            {
                const double x = rnd(0, 240), y = rnd(-50, 50), z = rnd(0, 30), s = rnd(0.3, 6);
                boxes.push_back({ B(origin.x + x, origin.y + y, origin.z + z, origin.x + x + s, origin.y + y + s * rnd(0.3, 1.5),
                                    origin.z + z + s * rnd(0.3, 1.5)), "a random box" });
            }
            Hold(world, boxes, before, now, 1 + trial % 4, wrong, hidden, hideable, tested);
        }
        std::printf("     random: %u tests, %u not seen, %u of them hidden, %u wrong\n", tested, hideable, hidden, wrong);
        Check(wrong == 0, "random cameras and boxes: nothing seen is called hidden");
    }

    // What it costs at the client's size (1792 x 1008, blocks of 8: 224 x 126 texels), told, not checked.
    {
        const Camera c = MakeAt(P(0, 0, 2), P(100, 0, 2));
        const Snapshot small = Take(world, c, 10);
        Snapshot s;
        s.pixelsX = 1792, s.pixelsY = 1008, s.block = 8, s.width = 224, s.height = 126;
        s.nearZ.resize(size_t(s.width) * s.height);
        s.farZ.resize(s.nearZ.size());
        for (uint32_t j = 0; j < s.height; ++j)
            for (uint32_t i = 0; i < s.width; ++i)
            {
                const size_t from = size_t(std::min(small.height - 1, j * small.height / s.height)) * small.width +
                                    std::min(small.width - 1, i * small.width / s.width);
                s.nearZ[size_t(j) * s.width + i] = small.nearZ[from];
                s.farZ[size_t(j) * s.width + i]  = small.farZ[from];
            }
        s.camera = c, s.frame = 10, s.valid = true;
        const Camera now = MakeAt(P(0.3, 0.2, 2), P(100, 3, 2));
        Buffer buffer;
        LARGE_INTEGER f, t0, t1;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&t0);
        for (int k = 0; k < 50; ++k) buffer.Build(s, now, 11);
        QueryPerformanceCounter(&t1);
        const double build = double(t1.QuadPart - t0.QuadPart) * 1e6 / double(f.QuadPart) / 50;
        QueryPerformanceCounter(&t0);
        uint32_t h = 0;
        for (int k = 0; k < 100; ++k)
            for (const Probe& p : probes) h += buffer.TestBox(p.box.mn, p.box.mx) == Buffer::Result::Hidden;
        QueryPerformanceCounter(&t1);
        const double test = double(t1.QuadPart - t0.QuadPart) * 1e6 / double(f.QuadPart) / (100.0 * probes.size());
        std::printf("     cost: a build of 224 x 126 texels %.0f microseconds, a box test %.3f microseconds (%u hidden)\n", build, test, h);
    }

    // The field of view changes (a zoom) between the snapshot and now.
    {
        float view[16], p0[16], p1[16];
        LookAt(P(0, 0, 2), P(100, 0, 2), view);
        Perspective(1.0f, float(kPixelsX) / kPixelsY, 0.3f, 1000.0f, p0);
        Perspective(0.6f, float(kPixelsX) / kPixelsY, 0.3f, 1000.0f, p1);
        Camera a, b;
        MakeCamera(view, p0, a);
        MakeCamera(view, p1, b);
        uint32_t wrong = 0, hidden = 0, hideable = 0, tested = 0;
        Hold(world, probes, a, b, 1, wrong, hidden, hideable, tested);
        Check(wrong == 0, "a zoom between the snapshot and now: nothing seen is called hidden");
    }

    // What is not known is not hidden.
    {
        const Camera c = MakeAt(P(0, 0, 2), P(100, 0, 2));
        Snapshot s = Take(world, c, 10);
        Buffer buffer;
        const Box behindWall = probes[0].box;
        Check(buffer.Build(s, c, 11) && buffer.TestBox(behindWall.mn, behindWall.mx) == Buffer::Result::Hidden, "behind the end wall: hidden");
        Check(!buffer.Build(s, c, 10 + 9), "a snapshot nine frames old is not used");
        Check(buffer.TestBox(behindWall.mn, behindWall.mx) == Buffer::Result::Unknown, "with no buffer, nothing is hidden");
        const Camera jumped = MakeAt(P(0, 60, 2), P(100, 60, 2));
        Check(!buffer.Build(s, jumped, 11), "a camera that jumped 60 yards (a teleport) uses no snapshot");
        Check(!buffer.Build(Snapshot{}, c, 11), "no snapshot: no buffer");
        Snapshot sky = s;
        std::fill(sky.farZ.begin(), sky.farZ.end(), kSky);
        Check(buffer.Build(sky, c, 11) && buffer.Occluding() == 0, "a snapshot of the sky occludes nothing");
        Check(buffer.TestBox(behindWall.mn, behindWall.mx) == Buffer::Result::Visible, "and hides nothing");
    }

    // An occluder that moves (a transport) is left out of the snapshot: nothing is hidden behind where it was.
    {
        World w = world;
        const Box ship = B(origin.x + 80, origin.y - 8, origin.z + 0, origin.x + 84, origin.y + 6, origin.z + 16);
        w.solids.push_back(ship);
        const Camera c = MakeAt(P(0, 0, 2), P(100, 0, 2));
        Snapshot s = Take(w, c, 10);
        const Box behindShip = B(origin.x + 100, origin.y - 2, origin.z + 6, origin.x + 101, origin.y + 0, origin.z + 9);
        Buffer buffer;
        buffer.Build(s, c, 11);
        Check(buffer.TestBox(behindShip.mn, behindShip.mx) == Buffer::Result::Hidden, "a box behind the ship is hidden with the ship in the snapshot");
        Exclude(s, ship.mn, ship.mx);
        buffer.Build(s, c, 11);
        Check(buffer.TestBox(behindShip.mn, behindShip.mx) == Buffer::Result::Visible, "with the ship left out, it is not");
        Snapshot t = Take(w, c, 10);
        const Box atCamera = B(origin.x - 1, origin.y - 1, origin.z, origin.x + 1, origin.y + 1, origin.z + 4);
        Exclude(t, atCamera.mn, atCamera.mx);
        Check(!t.valid, "a moving occluder at the camera voids the whole snapshot");
    }

    // A thin pillar: its edges are jumps, so a box just wider than it shows on both sides and is not hidden.
    {
        const Camera c = MakeAt(P(30, 0, 2), P(100, 0, 2));
        const Snapshot s = Take(world, c, 10);
        Buffer buffer;
        buffer.Build(s, c, 11);
        const Box wide = B(origin.x + 64, origin.y - 3, origin.z + 0.5, origin.x + 65, origin.y + 3, origin.z + 2);
        Check(Seen(world, c, wide), "a box wider than the pillar is seen around it");
        Check(buffer.TestBox(wide.mn, wide.mx) != Buffer::Result::Hidden, "and is not hidden");
    }

    // The verifier on a stand-in for the device.
    {
        struct Port : QueryPort
        {
            std::map<uint32_t, int> ready;   // handle -> frames left before done
            std::map<uint32_t, uint32_t> pixels;
            uint32_t next = 1, drawn = 0, dropped = 0, frame = 0;
            uint32_t seenKey = 0;
            uint32_t current = 0;
            bool Begin(uint32_t& h) override
            {
                h = next++;
                current = h;
                ready[h] = 2;
                return true;
            }
            void Draw(const float mn[3], const float[3]) override
            {
                ++drawn;
                pixels[current] = mn[0] == 99.0f ? 17u : 0u; // the box at x 99 is "seen"
            }
            void End(uint32_t) override {}
            int Read(uint32_t h, uint32_t& px) override
            {
                if (ready[h] < 0) return 0; // never done
                if (ready[h]-- > 0) return 0;
                px = pixels[h];
                return 1;
            }
            void Drop(uint32_t) override { ++dropped; }
        } port;

        Verifier v;
        v.NewFrame();
        const float seen[3] = { 99, 0, 0 }, hid[3] = { 1, 0, 0 }, top[3] = { 2, 1, 1 };
        for (uint32_t k = 1; k <= 10; ++k) v.Candidate(1, k, k == 7 ? seen : hid, top);
        v.Candidate(2, 0, hid, top); // no key: not checked
        Check(v.Candidates() == 10, "boxes without a key are not candidates");
        Check(v.Issue(port, 4, 1) == 4, "a frame issues its budget");
        v.NewFrame();
        for (uint32_t k = 1; k <= 10; ++k) v.Candidate(1, k, k == 7 ? seen : hid, top);
        v.Issue(port, 4, 2);
        v.NewFrame();
        for (uint32_t k = 1; k <= 10; ++k) v.Candidate(1, k, k == 7 ? seen : hid, top);
        v.Issue(port, 4, 3);
        Check(port.drawn == 12, "three frames: twelve boxes drawn, every candidate in turn");
        for (uint32_t f = 3; f < 8; ++f) v.Poll(port, f);
        Check(v.InFlight() == 0, "every query read back, none waited for");
        Check(v.Channel(1).verified == 12, "twelve verified on the channel");
        Check(v.Channel(1).missed == 1 && v.WorstPixels() == 17, "the box that was seen is a miss, its pixels noted");
        uint32_t keys[8];
        Check(v.Take(1, keys, 8) == 1 && keys[0] == 7, "its key is handed back to its channel");
        Check(v.Take(1, keys, 8) == 0 && v.Take(2, keys, 8) == 0, "once, and to no other channel");

        // A query that never ends is given up after a while and handed back to the port.
        v.NewFrame();
        v.Candidate(3, 5, hid, top);
        v.Issue(port, 1, 100);
        port.ready[port.next - 1] = -1;
        v.Poll(port, 130);
        Check(v.InFlight() == 1, "a query not done is waited for (without blocking)");
        v.Poll(port, 200);
        Check(v.InFlight() == 0 && port.dropped == 1 && v.GivenUp() == 1, "after sixty frames it is given up and dropped");
        v.Lost();
        Check(v.InFlight() == 0 && v.Candidates() == 0, "a lost device forgets everything in flight");
    }

    std::printf("%s (%d failure%s)\n", g_failures ? "FAILED" : "PASSED", g_failures, g_failures == 1 ? "" : "s");
    return g_failures ? 1 : 0;
}
