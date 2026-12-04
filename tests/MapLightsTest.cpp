// SPDX-License-Identifier: GPL-3.0-or-later
// The retail map lights: the light file reader, the client's point light terms, the rules, the flicker and the day on made-up
// records; which lights a draw is offered (the reach grid, the score, the best first); the rows a vertex program reads and a
// spot light's cone; with real files (WXL_MAP_LIGHTS: light file paths, ';' between) each file read whole, its tiles against
// its positions (game coordinates) and every light given terms the programs can use.

#include "Check.hpp"
#include "MapLightTestSupport.hpp"

#include "maplight/LightGrids.hpp"
#include "maplight/LightMath.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace
{
    using check::Check;
    using namespace maplighttest;

    /// The client's programs: colour / (c + l d + q d^2).
    float Falloff(const Attenuation& a, float d) { return 1.0f / (a.constant + a.linear * d + a.quadratic * d * d); }

    void Put(std::vector<uint8_t>& out, const void* p, size_t n)
    {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    }

    template <class T>
    void Put(std::vector<uint8_t>& out, T v)
    {
        Put(out, &v, sizeof(v));
    }

    void Chunk(std::vector<uint8_t>& out, const char (&tag)[5], const std::vector<uint8_t>& data)
    {
        const char reversed[4] = {tag[3], tag[2], tag[1], tag[0]};
        Put(out, reversed, 4);
        Put(out, static_cast<uint32_t>(data.size()));
        Put(out, data.data(), data.size());
    }

    std::vector<uint8_t> Entry(uint32_t id, uint8_t b, uint8_t g, uint8_t r, float x, float y, float z, float start, float end,
                               float intensity, int16_t mlta, bool spot)
    {
        std::vector<uint8_t> e;
        Put(e, id);
        Put(e, b), Put(e, g), Put(e, r), Put(e, uint8_t(0));
        Put(e, x), Put(e, y), Put(e, z), Put(e, start), Put(e, end), Put(e, intensity);
        Put(e, 0.0f), Put(e, 0.0f), Put(e, 0.0f); // rotation
        if (spot)
        {
            Put(e, 8.0f), Put(e, 0.5f), Put(e, 1.1f); // radius, inner, outer
            Put(e, uint16_t(31)), Put(e, uint16_t(32)), Put(e, mlta), Put(e, int16_t(-1));
        }
        else
        {
            Put(e, uint16_t(30)), Put(e, uint16_t(33)), Put(e, mlta), Put(e, int16_t(-1)), Put(e, uint16_t(0));
            Put(e, uint16_t(0x3800)); // half 0.5
        }
        return e;
    }

    void ParseMadeUp()
    {
        std::vector<uint8_t> file, version, points, spots, anims, tex;
        Put(version, uint32_t(20));
        for (uint8_t v : Entry(896906, 69, 232, 253, -542.09f, 625.93f, -12.99f, 2.56f, 10.62f, 0.8f, 0, false))
            points.push_back(v);
        for (uint8_t v : Entry(896914, 154, 254, 203, -538.78f, 623.75f, -16.11f, 3.66f, 11.72f, 0.7f, -1, false))
            points.push_back(v);
        spots = Entry(19154, 87, 255, 255, -209.37f, 452.49f, 11.49f, 36.63f, 100.0f, 1.0f, 18, true);
        Put(anims, 22.0f), Put(anims, 50.0f), Put(anims, int32_t(2));
        Put(tex, uint32_t(12345)), Put(tex, uint32_t(67890));
        Chunk(file, "MVER", version);
        Chunk(file, "MPL3", points);
        Chunk(file, "MSLT", spots);
        Chunk(file, "MTEX", tex);
        Chunk(file, "MLTA", anims);
        const File f = Parse(file);
        Check(f.ok && f.version == 20 && f.pointStride == 0x38, "a made-up light file v20 read whole (MPL3 stride 0x38)");
        Check(f.points.size() == 2 && f.spots.size() == 1 && f.animations.size() == 1 && f.otherChunks == 1,
              "its 2 point lights, 1 spot, 1 animation; MTEX counted as not read");
        const Record& p = f.points[0];
        Check(p.id == 896906 && p.b == 69 && p.g == 232 && p.r == 253 && Near(p.position.x, -542.09f) && Near(p.position.y, 625.93f) &&
                  Near(p.position.z, -12.99f) && Near(p.attenuationStart, 2.56f) && Near(p.attenuationEnd, 10.62f) &&
                  Near(p.intensity, 0.8f) && p.tileX == 30 && p.tileY == 33 && p.animation == 0 && !p.spot,
              "MPL3: id, BGRA, position, start, end, intensity, tiles, MLTA index at their offsets");
        Check(f.points[1].animation == -1, "MPL3: no animation is -1");
        const Record& s = f.spots[0];
        Check(s.spot && s.id == 19154 && Near(s.attenuationEnd, 100.0f) && s.tileX == 31 && s.tileY == 32 && s.animation == 18,
              "MSLT: the shared fields, its tiles at 0x38 and MLTA index at 0x3C");
        Check(Near(f.animations[0].amplitude, 22.0f) && Near(f.animations[0].frequency, 50.0f) && f.animations[0].function == 2,
              "MLTA: amplitude, frequency, function");

        // MPL2 (0x34): the same fields without flags and scale.
        std::vector<uint8_t> legion, mpl2 = Entry(7, 1, 2, 3, 10.0f, 20.0f, 30.0f, 0.0f, 5.0f, 1.0f, -1, false);
        mpl2.resize(0x34);
        Chunk(legion, "MVER", version);
        Chunk(legion, "MPL2", mpl2);
        const File l = Parse(legion);
        Check(l.ok && l.pointStride == 0x34 && l.points.size() == 1 && l.points[0].id == 7 && Near(l.points[0].position.z, 30.0f),
              "MPL2 (0x34) read as the same point lights");

        std::vector<uint8_t> cut(file.begin(), file.end() - 5);
        const File c = Parse(cut);
        Check(!c.ok && c.points.size() == 2, "a cut file: not ok, its whole chunks before the cut still read");
        std::vector<uint8_t> old, v18;
        Put(v18, uint32_t(18));
        Chunk(old, "MVER", v18);
        const File o = Parse(old);
        Check(o.ok && o.version == 18 && o.points.empty(), "a version 18 file: MVER alone, no lights");
        Check(!Parse({}).ok, "no bytes: not ok");
    }

    void Terms()
    {
        const Attenuation a = Attenuate(1.83f, 19.41f);
        Check(Near(Falloff(a, 1.83f), 1.0f) && Near(Falloff(a, 19.41f), kEndLevel),
              "1 at attenuationStart, kEndLevel at attenuationEnd");
        const Attenuation near = Attenuate(2.56f, 10.62f);
        Check(Near(near.constant, kMinConstant) && Near(Falloff(near, 10.62f), kEndLevel) && Falloff(near, 2.56f) < 1.0f,
              "a start past a quarter of its end: c held at kMinConstant, the end kept, under 1 at the start");
        Check(a.linear == 0.0f && a.constant <= 1.0f && a.constant >= kMinConstant && a.quadratic > 0.0f,
              "no linear term, c in [0.25, 1]");
        bool falling = true;
        for (float d = 0.0f; d < 40.0f; d += 0.5f)
            falling &= Falloff(a, d + 0.5f) <= Falloff(a, d);
        Check(falling, "the falloff never rises with distance");
        const Attenuation z = Attenuate(0.0f, 30.0f);
        Check(Near(z.constant, 1.0f) && Near(Falloff(z, 0.0f), 1.0f) && Near(Falloff(z, 30.0f), kEndLevel),
              "start 0: 1 at the light");
        const Attenuation big = Attenuate(56.85f, 87.91f);
        Check(Near(big.constant, kMinConstant) && Near(Falloff(big, 87.91f), kEndLevel) && Near(Falloff(big, 0.0f), 4.0f),
              "a start far into its end: 4 times at the centre (held to 1 by the programs), kEndLevel at the end");
        const Attenuation bad = Attenuate(20.0f, 10.0f);
        Check(Near(bad.constant, 1.0f) && Near(Falloff(bad, 10.0f), kEndLevel), "a start past its end read as 0");
        const Attenuation none = Attenuate(0.0f, 0.0f);
        Check(std::isfinite(none.quadratic) && Near(Falloff(none, 1.0f), kEndLevel), "no end: a light of one yard, finite terms");

        Record r;
        r.b = 69, r.g = 232, r.r = 253, r.intensity = 0.8f;
        const Vec3 c = Colour(r, 1.5f);
        Check(Near(c.x, 253.0f / 255.0f * 1.2f) && Near(c.y, 232.0f / 255.0f * 1.2f) && Near(c.z, 69.0f / 255.0f * 1.2f),
              "colour: the file's BGRA as red, green, blue / 255 * intensity * scale");
        Check(Near(Level({1.0f, 0.5f, 0.25f}, 2.0f), 1.0f / 3.0f), "Level keeps the linear term");
    }

    void Rules()
    {
        Record r;
        r.r = 255, r.intensity = 1.0f, r.attenuationEnd = 10.0f;
        Check(Rule(r, false) == Skip::None, "a lit point light is made");
        Record dark = r;
        dark.r = 0;
        Check(Rule(dark, false) == Skip::Dark, "a black light is left out");
        Record dim = r;
        dim.intensity = 0.0f;
        Check(Rule(dim, false) == Skip::Dark, "a light of no intensity is left out");
        Record rangeless = r;
        rangeless.attenuationEnd = 0.0f;
        Check(Rule(rangeless, false) == Skip::Range, "a light without an end is left out");
        Record lost = r;
        lost.position.x = std::nanf("");
        Check(Rule(lost, false) == Skip::Position, "a light at no position is left out");
        Record spot = r;
        spot.spot = true;
        Check(Rule(spot, false) == Skip::Spot && Rule(spot, true) == Skip::None, "a spot made only with spots on");
    }

    void Animations()
    {
        Check(Flicker({0.0f, 50.0f, 2}, 1.0f, 1) == 1.0f && Flicker({22.0f, 50.0f, 0}, 1.0f, 1) == 1.0f &&
                  Flicker({22.0f, 0.0f, 2}, 1.0f, 1) == 1.0f && Flicker({22.0f, 50.0f, 7}, 1.0f, 1) == 1.0f,
              "no amplitude, function 0, no frequency or an unknown function: steady");
        bool bounded = true, moves = false, apart = false;
        for (int function = 1; function <= 3; ++function)
        {
            const float first = Flicker({22.0f, 50.0f, function}, 0.0f, 896906);
            for (float t = 0.0f; t < 10.0f; t += 0.013f)
            {
                const float f = Flicker({22.0f, 50.0f, function}, t, 896906);
                bounded &= f >= 1.0f - 0.22f - 1e-5f && f <= 1.0f + 1e-5f;
                moves |= std::fabs(f - first) > 0.05f;
                apart |= std::fabs(f - Flicker({22.0f, 50.0f, function}, t, 896910)) > 0.02f;
            }
        }
        Check(bounded, "sine, noise and step stay within [1 - amplitude / 100, 1]");
        Check(moves && apart, "they move, and two lights of one animation apart");
        const float a = Flicker({22.0f, 50.0f, 2}, 3.0f, 5), b = Flicker({22.0f, 50.0f, 2}, 3.002f, 5);
        Check(std::fabs(a - b) < 0.01f, "noise (2) is smooth: 2 ms apart within 1%");
        Check(Flicker({100.0f, 50.0f, 1}, 0.3f, 5) >= 0.0f && Flicker({400.0f, 50.0f, 2}, 0.3f, 5) >= 0.0f,
              "amplitude held to 100%");

        Check(Daylight(0.0f) == 0.0f && Daylight(0.5f) == 1.0f && Daylight(0.25f) > 0.0f && Daylight(0.25f) < 1.0f &&
                  Daylight(1.0f) == 0.0f,
              "daylight: 0 at midnight, 1 at noon, between at 6h");
        Check(Scale(0.0f) == 1.0f && Scale(0.5f) == 1.0f && Scale(0.25f) == 1.0f, "the colour scale is 1 at every time of day");
    }

    void Offers()
    {
        const Attenuation a = Attenuate(4.0f, 20.0f);
        Check(Near(Level(a, 20.0f), kEndLevel, 1e-3f), "choice: Level is the client's falloff, kEndLevel at the end");

        // A light at the draw's centre gives it more than the same light 15 yards off; twice as bright gives twice as much.
        const Vec3 centre{100.0f, 200.0f, 10.0f};
        const Offer here{centre, a, 1.0f};
        const Offer off{{115.0f, 200.0f, 10.0f}, a, 1.0f};
        Check(Score(here, centre, 20.0f) > Score(off, centre, 20.0f), "choice: a nearer light scores more");
        Check(Near(Score({centre, a, 2.0f}, centre, 20.0f), 2.0f * Score(here, centre, 20.0f)),
              "choice: the score follows the brightness");
        Check(Near(Score(off, centre, 0.0f), Level(a, 15.0f)), "choice: radius 0 scores at the centre");

        Check(Reaches({130.0f, 200.0f, 10.0f}, 20.0f, centre, 15.0f), "choice: reach 20 + radius 15 touches 30 yards off");
        Check(!Reaches({140.0f, 200.0f, 10.0f}, 20.0f, centre, 15.0f), "choice: 40 yards off does not");

        // The grid by reach: a light 70 yards off of reach 80 is offered to a small draw, once; one of reach 10 is not.
        const std::vector<Vec3> at{{170.0f, 200.0f, 10.0f}, {170.0f, 210.0f, 10.0f}, {100.0f, 200.0f, 10.0f}, {-900.0f, 5000.0f, 0.0f}};
        const std::vector<float> ends{80.0f, 10.0f, 5.0f, 30.0f};
        ReachGrid grid;
        grid.Build(at, ends);
        std::vector<uint32_t> got;
        grid.Query(centre, 2.0f, [&](uint32_t i) { got.push_back(i); });
        std::set<uint32_t> once(got.begin(), got.end());
        Check(once.size() == got.size(), "choice: the reach grid gives a light once");
        Check(once.count(0) == 1 && once.count(2) == 1, "choice: the far light of long reach and the near one are offered");
        Check(once.count(1) == 0 && once.count(3) == 0, "choice: lights whose reach misses the draw's cells are not");
        got.clear();
        grid.Query({-900.0f, 5000.0f, 0.0f}, 1.0f, [&](uint32_t i) { got.push_back(i); });
        Check(got.size() == 1 && got[0] == 3, "choice: a light thousands of yards away has its own cells");
        got.clear();
        grid.Query({1.0e9f, 0.0f, 0.0f}, 1.0f, [&](uint32_t i) { got.push_back(i); });
        Check(got.empty(), "choice: a draw off the grid is offered nothing");
        ReachGrid none;
        none.Build({}, {});
        int calls = 0;
        none.Query(centre, 10.0f, [&](uint32_t) { ++calls; });
        Check(none.Empty() && calls == 0, "choice: no lights, nothing offered");

        // Reaches spanning more than kGridMaxSide cells: coarser cells, a superset of what reaches.
        const std::vector<Vec3> wide{{-17000.0f, -17000.0f, 0.0f}, {17000.0f, 17000.0f, 0.0f}, {10.0f, 10.0f, 0.0f}, {70.0f, 10.0f, 0.0f}};
        const std::vector<float> reach{10.0f, 10.0f, 10.0f, 10.0f};
        ReachGrid coarse;
        coarse.Build(wide, reach);
        std::vector<int> seen(wide.size(), 0);
        coarse.Query({5.0f, 5.0f, 0.0f}, 0.0f, [&](uint32_t i) { ++seen[i]; });
        Check(coarse.Shift() >= 1 && seen[2] == 1 && seen[0] == 0 && seen[1] == 0,
              "choice: a wide map: coarser cells, the near light offered, the far ones not");

        int world = 0, frame = 0;
        Check(ForWorld(&world, &world) && !ForWorld(&frame, &world) && !ForWorld(nullptr, &world) && !ForWorld(&world, nullptr),
              "only the world's scene is added to: a model frame's scene, or none, is passed through");

        // The best first, ties by distance then in the order offered; a 5th dropped.
        int tag[6];
        std::vector<Pick> picks{{&tag[0], 1.0f, 9.0f}, {&tag[1], 3.0f, 1.0f}, {&tag[2], 2.0f, 4.0f}, {&tag[3], 2.0f, 1.0f},
                                {&tag[4], 0.5f, 0.0f}, {&tag[5], 2.0f, 1.0f}};
        Check(KeepBest(picks, 4) == 4, "choice: 4 kept of 6");
        Check(picks[0].light == &tag[1] && picks[1].light == &tag[3] && picks[2].light == &tag[5] && picks[3].light == &tag[2],
              "choice: highest score first, then nearest, then the order offered");
        std::vector<Pick> two{{&tag[0], 1.0f, 0.0f}, {&tag[1], 2.0f, 0.0f}};
        Check(KeepBest(two, 4) == 2 && two[0].light == &tag[1], "choice: fewer than 4 all kept, best first");
    }

    /// A light reaching a vertex on the edge of two chunks is given to both: the chunks' ground boxes, the lights offered by
    /// the reach grid over each box's square and kept when they reach the box.
    void ChunkEdges()
    {
        Random unit(12345u);
        std::vector<Vec3> at;
        std::vector<float> ends;
        for (int i = 0; i < 400; ++i)
        {
            at.push_back({unit(0, 400), unit(0, 400), unit(0, 40)});
            ends.push_back(3.0f + unit(0, 85));
        }
        ReachGrid grid;
        grid.Build(at, ends);
        const float side = 100.0f / 3.0f;
        uint32_t points = 0, missed = 0, reached = 0;
        for (int c = 0; c < 200; ++c)
        {
            const float x0 = 50.0f + unit(0, 300), y0 = 50.0f + unit(0, 300), z = 10.0f + unit(0, 20);
            const Box a{{x0, y0, z - 4.0f}, {x0 + side, y0 + side, z + 4.0f}};
            const Box b{{x0 + side, y0, z - 4.0f}, {x0 + 2 * side, y0 + side, z + 4.0f + unit(0, 60)}};
            const auto gather = [&](const Box& box) {
                const Vec3 centre{(box.b.x + box.t.x) * 0.5f, (box.b.y + box.t.y) * 0.5f, (box.b.z + box.t.z) * 0.5f};
                std::set<uint32_t> out;
                grid.Query(centre, std::max(box.t.x - box.b.x, box.t.y - box.b.y) * 0.5f, [&](uint32_t i) {
                    if (ReachesBox(at[i], ends[i], box))
                        out.insert(i);
                });
                return out;
            };
            const std::set<uint32_t> ga = gather(a), gb = gather(b);
            for (int k = 0; k <= 16; ++k)
            {
                const Vec3 v{x0 + side, y0 + side * static_cast<float>(k) / 16.0f, z + (unit(0, 1) - 0.5f) * 8.0f};
                ++points;
                for (uint32_t i = 0; i < at.size(); ++i)
                {
                    if (Distance2(at[i], v) >= ends[i] * ends[i])
                        continue;
                    ++reached;
                    missed += (ga.count(i) && gb.count(i)) ? 0 : 1;
                }
            }
        }
        std::printf("chunk edges: %u shared vertices, %u (light, vertex) pairs within reach, %u missing on a side\n", points, reached, missed);
        Check(reached > 0 && missed == 0, "chunks: a light reaching a shared vertex is given to both");
    }

    void Rows()
    {
        const WXL_MapLightRows point = MakeRows({110.0f, 220.0f, 30.0f}, {100.0f, 200.0f, 10.0f}, 20.0f, {0.5f, 0.25f, 0.125f},
                                                {0.25f, 0.0f, 0.05f}, nullptr);
        Check(point.position[0] == 10.0f && point.position[1] == 20.0f && point.position[2] == 20.0f && point.endWindow == 0.2f,
              "rows: position less the origin, 4 / end");
        Check(point.colour[0] == 0.5f && point.colour[2] == 0.125f && point.constant == 0.25f && point.quadratic == 0.05f,
              "rows: colour, terms");
        Check(point.cosInner == 0.0f && point.cosOuter == 0.0f && point.direction[0] == 0.0f && point.direction[2] == 0.0f &&
                  point.reserved == 0.0f,
              "rows: a point's cone is zero");
        const Cone cone{{0.0f, 0.0f, -1.0f}, 0.9f, 0.5f};
        const WXL_MapLightRows spot = MakeRows({110.0f, 220.0f, 30.0f}, {100.0f, 200.0f, 10.0f}, 20.0f, {0.5f, 0.25f, 0.125f},
                                               {0.25f, 0.0f, 0.05f}, &cone);
        Check(spot.cosInner == 0.9f && spot.direction[2] == -1.0f && spot.cosOuter == 0.5f,
              "rows: a spot's inner cosine, direction, outer cosine");
        Check(MakeRows({0, 0, 0}, {0, 0, 0}, 0.0f, {1, 1, 1}, {1, 0, 0}, nullptr).endWindow == 0.0f, "rows: no end, no window");
        static_assert(sizeof(WXL_MapLightRows) == 64 && sizeof(WXL_MapLightLamp) == 80, "the contract's structures keep their sizes");

        // Spots: +Z turned by Rz Ry Rx; the usual (pi, 0, pi) points at the ground; the angles whole openings.
        Record spotRecord;
        spotRecord.spot = true;
        spotRecord.rotation = {3.14159265f, 0.0f, 3.14159265f};
        spotRecord.innerAngle = 1.0471976f; // 60 degrees: 30 a side
        spotRecord.outerAngle = 2.0943951f; // 120 degrees: 60 a side
        const Cone down = SpotCone(spotRecord);
        Check(std::fabs(down.direction.z + 1.0f) < 1e-5f && std::fabs(down.direction.x) < 1e-5f && std::fabs(down.direction.y) < 1e-5f,
              "spots: rotation (pi, 0, pi) shines down");
        Check(std::fabs(down.cosInner - 0.8660254f) < 1e-5f && std::fabs(down.cosOuter - 0.5f) < 1e-5f,
              "spots: the half angles' cosines");
        spotRecord.rotation = {0.0f, 0.0f, 0.0f};
        Check(std::fabs(SpotCone(spotRecord).direction.z - 1.0f) < 1e-6f, "spots: no rotation shines up (+Z)");
        spotRecord.rotation = {0.0f, 1.5707963f, 0.0f};
        Check(std::fabs(SpotCone(spotRecord).direction.x - 1.0f) < 1e-5f, "spots: y a quarter turn tilts +Z to +X");
        Check(ConeFactor(down, {0, 0, -10}) == 1.0f && ConeFactor(down, {10, 0, 0}) == 0.0f, "spots: whole within, nothing past");
        const float mid = ConeFactor(down, {7.0710678f, 0, -7.0710678f});
        Check(mid > 0.0f && mid < 1.0f, "spots: between the angles, partly");
        spotRecord.innerAngle = 2.0f, spotRecord.outerAngle = 1.0f;
        const Cone odd = SpotCone(spotRecord);
        Check(odd.cosInner > odd.cosOuter, "spots: an inner angle past the outer one held under it");
    }

    std::vector<std::string> Split(const char* list)
    {
        std::vector<std::string> out;
        const std::string s = list ? list : "";
        size_t at = 0;
        while (at <= s.size())
        {
            const size_t end = s.find(';', at);
            const std::string part = s.substr(at, end == std::string::npos ? std::string::npos : end - at);
            if (!part.empty())
                out.push_back(part);
            if (end == std::string::npos)
                break;
            at = end + 1;
        }
        return out;
    }

    void RealFiles()
    {
        const std::vector<std::string> files = Split(std::getenv("WXL_MAP_LIGHTS"));
        if (files.empty())
        {
            std::printf("skip real files: WXL_MAP_LIGHTS not set\n");
            return;
        }
        for (const std::string& path : files)
        {
            std::ifstream in(path, std::ios::binary);
            if (!in)
            {
                Check(false, ("read " + path).c_str());
                continue;
            }
            const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const File f = Parse(bytes);
            const std::string name = path.substr(path.find_last_of("/\\") + 1);
            std::printf("%s: v%u, %zu point (stride 0x%X), %zu spot, %zu animations, %u other chunks\n", name.c_str(), f.version,
                        f.points.size(), f.pointStride, f.spots.size(), f.animations.size(), f.otherChunks);
            Check(f.ok && f.version == 20 && !f.points.empty(), (name + ": read whole, version 20, point lights").c_str());
            std::set<uint32_t> ids;
            uint32_t tiled = 0, all = 0, animIndex = 0, made = 0, finite = 0;
            for (const auto* list : {&f.points, &f.spots})
                for (const Record& r : *list)
                {
                    ++all;
                    ids.insert(r.id + (r.spot ? 0x80000000u : 0u));
                    // The tile names: X from y, Y from x (game coordinates).
                    const int tx = static_cast<int>(std::floor(32.0f - r.position.y / 533.33333f));
                    const int ty = static_cast<int>(std::floor(32.0f - r.position.x / 533.33333f));
                    tiled += (tx == r.tileX && ty == r.tileY) ? 1 : 0;
                    animIndex += (r.animation >= -1 && r.animation < static_cast<int>(f.animations.size())) ? 1 : 0;
                    if (Rule(r, true) == Skip::None)
                    {
                        ++made;
                        const Attenuation a = Attenuate(r.attenuationStart, r.attenuationEnd);
                        const Vec3 c = Colour(r, 1.0f);
                        finite += (std::isfinite(a.constant) && std::isfinite(a.quadratic) && a.constant >= kMinConstant &&
                                   a.quadratic > 0.0f && std::isfinite(c.x) && Near(Falloff(a, r.attenuationEnd), kEndLevel, 1e-3f))
                                      ? 1
                                      : 0;
                    }
                }
            std::printf("%s: %u of %u on their own tile, %u made\n", name.c_str(), tiled, all, made);
            Check(ids.size() == all, (name + ": every light id once").c_str());
            Check(tiled == all, (name + ": every light on the tile it names (positions in game coordinates)").c_str());
            Check(animIndex == all, (name + ": every MLTA index -1 or into MLTA").c_str());
            Check(finite == made && made > 0, (name + ": every made light has finite terms, kEndLevel at its end").c_str());
        }
    }
}

int main()
{
    ParseMadeUp();
    Terms();
    Rules();
    Animations();
    Offers();
    ChunkEdges();
    Rows();
    RealFiles();
    return check::Finish();
}
