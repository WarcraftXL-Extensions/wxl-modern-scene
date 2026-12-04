// SPDX-License-Identifier: GPL-3.0-or-later
// The occlusion from an earlier frame's depth, on made-up worlds of solid boxes ray cast at full resolution: the camera,
// the snapshot of blocks, its reprojection into a camera that moved, turned, jumped or aged, and the box test, held to
// the rule that a box seen in the current frame is never called hidden.

#include "Check.hpp"
#include "OcclusionWorld.hpp"

#include "occlusion/Occlusion.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <windows.h>
#include <vector>

using namespace fixture;
using namespace scene::occlusion;
using check::Check;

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

    return check::Finish();
}
