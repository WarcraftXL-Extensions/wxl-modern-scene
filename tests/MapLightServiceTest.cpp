// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.maplight contract on made-up maps (no client): every query of the table and of its C++ wrapper (lights in a box, in
// a terrain chunk's ground box, near a place, shared by a frame, the map's lamps), the colour scale and the two stamps, the
// answers kept for a chunk.

#include "Check.hpp"
#include "MapLightStateSupport.hpp"

#include <wxl/MapLight.hpp>

#include <cmath>
#include <cstddef>
#include <cstring>
#include <set>
#include <vector>

namespace
{
    using check::Check;
    using namespace maplighttest;

    void Contract()
    {
        static_assert(offsetof(WXL_MapLightApi, LightsInBox) < offsetof(WXL_MapLightApi, ColourScale) &&
                      offsetof(WXL_MapLightApi, ColourScale) < offsetof(WXL_MapLightApi, Generation) &&
                      offsetof(WXL_MapLightApi, Generation) < offsetof(WXL_MapLightApi, ColourStamp) &&
                      offsetof(WXL_MapLightApi, ColourStamp) < offsetof(WXL_MapLightApi, LightCount) &&
                      offsetof(WXL_MapLightApi, LightCount) < offsetof(WXL_MapLightApi, LightsInChunk) &&
                      offsetof(WXL_MapLightApi, LightsInChunk) < offsetof(WXL_MapLightApi, LightsNear) &&
                      offsetof(WXL_MapLightApi, LightsNear) < offsetof(WXL_MapLightApi, SharedLights) &&
                      offsetof(WXL_MapLightApi, SharedLights) < offsetof(WXL_MapLightApi, Lamps),
                      "the members keep their order: they are only ever appended");
        const WXL_MapLightApi& t = T();
        Check(t.structSize == sizeof(WXL_MapLightApi) && t.apiVersion == WXL_MAP_LIGHT_API_VERSION && WXL_MAP_LIGHT_API_VERSION == 1,
              "the table: its size and version 1");
        Check(t.LightsInBox && t.ColourScale && t.Generation && t.ColourStamp && t.LightCount && t.LightsInChunk && t.LightsNear &&
                  t.SharedLights && t.Lamps,
              "the table: every member set");
        Check(std::strcmp(wxl::ServiceTraits<wxl::MapLight>::kName, "wxl.maplight") == 0 &&
                  wxl::ServiceTraits<wxl::MapLight>::kVersion == 1,
              "the service's name and version");
    }

    void Absent()
    {
        S().Unload();
        WXL_MapLightRows rows[4];
        WXL_MapLightLamp lamps[4];
        uint32_t reached = 77, frame = 0;
        Check(!S().Active() && T().LightCount() == 0 && T().ColourScale() == 0.0f, "no map: no light, no colour scale");
        Check(T().LightsInBox(kBox, kEye, rows, 4, &reached) == 0 && reached == 0, "no map: nothing in a box, reached 0");
        reached = 77;
        Check(T().LightsInChunk(kBox, kEye, rows, 4, &reached) == 0 && reached == 0, "no map: nothing in a chunk");
        const float centre[3] = {0, 0, 0};
        Check(T().LightsNear(centre, 50.0f, centre, rows, 4, nullptr) == 0, "no map: nothing near");
        Check(T().SharedLights(rows, 4, &frame) == 0, "no map: nothing shared");
        reached = 77;
        Check(T().Lamps(kBox, lamps, 4, &reached) == 0 && reached == 0, "no map: no lamps");
    }

    void MadeMap()
    {
        std::vector<Record> points = Line(6).points;
        points.push_back(Point(200, 0, 0, 0, 1, 10, 1.0f, 0, 0, 0));      // black: left out
        points.push_back(Point(201, 0, 0, 0, 1, 0.0f));                    // no reach: left out
        File file = MakeFile(points, {Spot(900, 10, 10, 10, 40)});
        const uint32_t before = T().Generation();
        S().Configure(Quiet());
        const MapInfo info = S().Load("Test", &file);
        Check(info.made == 7 && info.points == 8 && info.spots == 1 && info.skipped[static_cast<size_t>(Skip::Dark)] == 1 &&
                  info.skipped[static_cast<size_t>(Skip::Range)] == 1,
              "a map's lights made: 6 points and 1 spot, a black light and one without reach left out");
        Check(T().Generation() != before && T().LightCount() == 7, "loading changes the generation; the map has 7 lights");
        const Pool* pool = S().ActivePool();
        const uint32_t generation = T().Generation();
        S().Load("Test", &file);
        Check(S().ActivePool() == pool && T().Generation() != generation,
              "the same map loaded again finds its lights made, and changes the generation");
        File changed = file;
        changed.points[0].position.x += 1.0f;
        S().Load("Test", &changed);
        Check(S().ActivePool() != pool && S().ActivePool()->Size() == pool->Size(),
              "a file of the same name and count with another light: new lights made");
        S().Load("Test", &file);
        Check(S().ActivePool() == pool, "...and the first ones found again");
        Check(T().ColourScale() == 1.0f, "the colour scale is 1 with lights");
        S().Unload();
        Check(!S().Active() && T().ColourScale() == 0.0f && T().LightCount() == 0, "leaving the map: no lights, scale 0");
        Check(S().Load("Test", nullptr).made == 0 && !S().Active(), "a map without a file has no lights");
    }

    void FrameColours()
    {
        File file = MakeFile({Point(1, 0, 0, 0, 1, 30, 1.0f, 255, 255, 255), Point(2, 100, 0, 0, 1, 30)}, {}, {{50.0f, 50.0f, 2}});
        file.points[0].animation = 0;
        Settle(file);
        const uint32_t stamp = T().ColourStamp();
        S().Frame(0.5f, 2.0, {0, 0, 10});
        Check(T().ColourStamp() == stamp, "no flicker: the colours of a frame are those of the frame before, the stamp stays");
        Options flicker = Quiet();
        flicker.flicker = true;
        S().Configure(flicker);
        const float box[6] = {-5, -5, -5, 5, 5, 5};
        const float zero[3] = {0, 0, 0};
        WXL_MapLightRows a{}, b{};
        S().Frame(0.5f, 3.0, {0, 0, 10});
        const uint32_t s1 = T().ColourStamp();
        T().LightsInBox(box, zero, &a, 1, nullptr);
        S().Frame(0.5f, 3.37, {0, 0, 10});
        T().LightsInBox(box, zero, &b, 1, nullptr);
        Check(T().ColourStamp() != s1 && s1 != stamp, "flicker: each frame's colours are another, the stamp changes");
        Check(a.colour[0] != b.colour[0] && a.colour[0] <= 1.0f && b.colour[0] <= 1.0f && a.colour[0] >= 0.4f,
              "flicker: the colour moves, never above the file's, never past the amplitude");
        const float distant[6] = {95, -5, -5, 105, 5, 5};
        T().LightsInBox(distant, zero, &a, 1, nullptr);
        S().Frame(0.5f, 3.9, {0, 0, 10});
        T().LightsInBox(distant, zero, &b, 1, nullptr);
        Check(a.colour[0] == b.colour[0], "a light without an animation keeps its colour");
        S().Configure(Quiet());
        S().Frame(0.5f, 4.0, {0, 0, 10});
        const uint32_t after = T().ColourStamp();
        S().Frame(0.5f, 4.1, {0, 0, 10});
        Check(T().ColourStamp() == after, "flicker switched off: the stamp settles at once");
        WXL_MapLightRows steady{};
        T().LightsInBox(box, zero, &steady, 1, nullptr);
        Check(Near(steady.colour[0], 1.0f), "flicker off: the file's colour times the scale");
        Check(T().Generation() == S().Generation(), "the table answers from the state");
    }

    void BoxQueries()
    {
        Settle(Line(6));
        WXL_MapLightRows rows[8];
        uint32_t reached = 0;
        uint32_t n = T().LightsInBox(kBox, kEye, rows, 8, &reached);
        std::set<int> xs;
        for (uint32_t i = 0; i < n; ++i)
            xs.insert(static_cast<int>(std::lround(rows[i].position[0] + kEye[0])));
        Check(n == 3 && reached == 3 && xs == std::set<int>({0, 50, 100}),
              "lights in a box: those whose reach touches it (3 of 6)");
        const WXL_MapLightRows& r = rows[0];
        Check(Near(r.position[1], -kEye[1]) && Near(r.position[2], 10.0f - kEye[2]), "positions are less the camera given");
        Check(Near(r.endWindow, 4.0f / 30.0f) && Near(r.colour[0], 1.0f) && Near(r.colour[1], 200.0f / 255.0f) &&
                  Near(r.colour[2], 100.0f / 255.0f),
              "rows: 4 / end, the file's colour times intensity and the scale");
        const Attenuation terms = Attenuate(2.0f, 30.0f);
        Check(Near(r.constant, terms.constant) && r.linear == 0.0f && Near(r.quadratic, terms.quadratic) && r.cosInner == 0.0f &&
                  r.cosOuter == 0.0f && r.direction[2] == 0.0f && r.reserved == 0.0f,
              "rows: the client's terms; a point's cone zero");
        WXL_MapLightRows again[8];
        T().LightsInBox(kBox, kEye, again, 8, nullptr);
        Check(std::memcmp(rows, again, n * sizeof(WXL_MapLightRows)) == 0,
              "the same box gives the same lights in the same order");

        n = T().LightsInBox(kBox, kEye, rows, 2, &reached);
        Check(n == 2 && reached == 3, "more reach the box than asked: 2 written, 3 reaching");
        Check(Near(rows[0].position[0] + kEye[0], 50.0f), "...and the one giving the box the most (at its centre) first");
        Check(T().LightsInBox(kBox, kEye, nullptr, 2, &reached) == 0 && reached == 0 && T().LightsInBox(kBox, kEye, rows, 0, &reached) == 0 &&
                  T().LightsInBox(nullptr, kEye, rows, 2, nullptr) == 0 && T().LightsInBox(kBox, nullptr, rows, 2, nullptr) == 0,
              "no output, no room, no box or no camera: 0");
        const float empty[6] = {1000, 1000, 0, 1010, 1010, 10};
        Check(T().LightsInBox(empty, kEye, rows, 8, &reached) == 0 && reached == 0, "a box no light reaches: 0");

        File spot = MakeFile({}, {Spot(7, 0, 0, 10, 40)});
        Settle(spot);
        const float under[6] = {-5, -5, 0, 5, 5, 5};
        const float origin[3] = {0, 0, 0};
        n = T().LightsInBox(under, origin, rows, 8, nullptr);
        const Cone cone = SpotCone(spot.spots[0]);
        Check(n == 1 && Near(rows[0].direction[2], cone.direction.z) && Near(rows[0].cosInner, cone.cosInner) &&
                  Near(rows[0].cosOuter, cone.cosOuter) && rows[0].direction[2] < -0.99f,
              "a spot's rows carry its direction and cosines");
    }

    void ChunkQueries()
    {
        Settle(Line(6));
        WXL_MapLightRows chunk[8], box[8];
        const float ground[6] = {20, -5, 0, 80, 5, 20};
        uint32_t reached = 0;
        const uint32_t n = T().LightsInChunk(ground, kEye, chunk, 8, &reached);
        const uint32_t m = T().LightsInBox(ground, kEye, box, 8, nullptr);
        Check(n == 3 && reached == 3 && m == 3 && std::memcmp(chunk, box, sizeof chunk[0] * 3) == 0,
              "a chunk's lights are those of its box, in the same order");
        Minute minute = S().TakeMinute();
        Check(minute.chunks.chunks == 1 && minute.chunks.made == 1 && minute.chunks.given == 0,
              "the first ask works out and keeps the answer");
        WXL_MapLightRows again[8];
        T().LightsInChunk(ground, kEye, again, 8, nullptr);
        minute = S().TakeMinute();
        Check(minute.chunks.given == 1 && std::memcmp(chunk, again, sizeof chunk[0] * 3) == 0,
              "the second is given the kept lights, the same rows");
        const float camera2[3] = {500.0f, 500.0f, 5.0f};
        T().LightsInChunk(ground, camera2, again, 8, nullptr);
        Check(Near(again[0].position[0] + camera2[0], chunk[0].position[0] + kEye[0]),
              "kept lights, rows made with the camera of this call");
        S().TakeMinute();
        const float raised[6] = {20, -5, 0, 80, 5, 25};
        T().LightsInChunk(raised, kEye, again, 8, nullptr);
        minute = S().TakeMinute();
        Check(minute.chunks.given == 0 && minute.chunks.made == 1, "the same square under other heights is another answer");
        T().LightsInChunk(ground, kEye, again, 2, &reached);
        minute = S().TakeMinute();
        Check(minute.chunks.given == 0 && reached == 3, "asked fewer than kept: worked out, the best 2");

        Options off = Quiet();
        off.terrainKeep = false;
        S().Configure(off);
        for (int i = 0; i < 3; ++i)
            T().LightsInChunk(ground, kEye, again, 8, nullptr);
        minute = S().TakeMinute();
        Check(minute.chunks.given == 0 && minute.chunks.made == 0 && minute.chunks.chunks == 3,
              "MapLightTerrainKeep off: worked out each time");
        S().Configure(Quiet());

        // Kept for 300 asks: one in kCheckEvery is worked out again and compared, none differing.
        File fresh = Line(6);
        S().Load("Test", &fresh);
        S().TakeMinute();
        for (int i = 0; i < 300; ++i)
            T().LightsInChunk(ground, kEye, again, 8, nullptr);
        minute = S().TakeMinute();
        Check(minute.chunks.given >= 290 && minute.chunks.checked >= 1 && minute.chunks.differing == 0,
              "kept answers are checked now and then: none differ");

        // Loading a map makes the kept answers stale.
        S().Load("Test", &fresh);
        T().LightsInChunk(ground, kEye, again, 8, nullptr);
        minute = S().TakeMinute();
        Check(minute.chunks.given == 0, "another generation: nothing kept is given");

        // More reaching than are kept: worked out each time.
        std::vector<Record> crowd;
        for (uint32_t i = 0; i < 60; ++i)
            crowd.push_back(Point(i, 0, 0, 5, 1, 30));
        const File packed = MakeFile(crowd);
        Settle(packed);
        WXL_MapLightRows many[64];
        const float spot[6] = {-5, -5, 0, 5, 5, 10};
        Check(T().LightsInChunk(spot, kEye, many, 64, &reached) == 60 && reached == 60,
              "60 lights reach a chunk: all 60 written");
        T().LightsInChunk(spot, kEye, many, 64, nullptr);
        minute = S().TakeMinute();
        Check(minute.chunks.given == 0 && minute.chunks.past == 2 && minute.chunks.maxLights == 60,
              "more than 48: never kept, counted");
        Check(T().LightsInChunk(spot, kEye, many, 40, &reached) == 40 && reached == 60,
              "more than asked: the best 40, 60 reaching");
        Check(T().LightsInChunk(spot, kEye, nullptr, 40, &reached) == 0 && reached == 0, "no output: 0");
    }

    void TerrainSkip()
    {
        Settle(Line(6));
        Options o = Quiet();
        o.terrainSkipChoice = true;
        S().Configure(o);
        WXL_MapLightRows rows[4];
        T().LightsInChunk(kBox, kEye, rows, 4, nullptr);
        Check(S().SkipsTerrainChoice(), "the terrain asks the service: its own choice among the map lights is left unmade");
        for (uint32_t i = 0; i < kChunkRecent; ++i)
            S().Frame(0.5f, 1.0, {0, 0, 10});
        Check(S().SkipsTerrainChoice(), "...for kChunkRecent world frames");
        S().Frame(0.5f, 1.0, {0, 0, 10});
        Check(!S().SkipsTerrainChoice(),
              "...then the choice is made again: a terrain that stopped asking is not left without map lights");
        T().LightsInChunk(kBox, kEye, rows, 4, nullptr);
        o.terrainSkipChoice = false;
        S().Configure(o);
        Check(!S().SkipsTerrainChoice(), "MapLightTerrainSkipChoice off: the choice is always made");
    }

    void NearQueries()
    {
        std::vector<Record> points = Line(6).points;
        points.push_back(Point(300, 120, 0, 10, 1, 30, 0.0001f, 1, 0, 0)); // made, but black at 8 bits
        Settle(MakeFile(points));
        WXL_MapLightRows rows[8];
        const float centre[3] = {120, 0, 10}, origin[3] = {0, 0, 0};
        uint32_t reached = 0;
        uint32_t n = T().LightsNear(centre, 80.0f, origin, rows, 8, &reached);
        Check(n == 4 && reached == 4, "near: the lights touching the cube of half side 80 (4 of 6), the black one left out");
        Check(Near(rows[0].position[0], 100.0f) && Near(rows[1].position[0], 150.0f) && Near(rows[2].position[0], 50.0f) &&
                  Near(rows[3].position[0], 200.0f),
              "near: nearest first");
        n = T().LightsNear(centre, 80.0f, centre, rows, 2, &reached);
        Check(n == 2 && reached == 4 && Near(rows[0].position[0], -20.0f) && Near(rows[1].position[0], 30.0f),
              "near: at most `max`, the nearest, positions less the origin given");
        Check(T().LightsNear(centre, 0.0f, origin, rows, 8, nullptr) == 0 && T().LightsNear(centre, -1.0f, origin, rows, 8, nullptr) == 0 &&
                  T().LightsNear(nullptr, 80.0f, origin, rows, 8, nullptr) == 0 && T().LightsNear(centre, 80.0f, nullptr, rows, 8, nullptr) == 0 &&
                  T().LightsNear(centre, 80.0f, origin, nullptr, 8, nullptr) == 0,
              "near: no radius, no centre, no origin or no output: 0");
    }

    void SharedQueries()
    {
        Settle(Line(6), Quiet(), {120, 0, 10});
        S().Frame(0.5f, 1.0, {120, 0, 10});
        WXL_MapLightRows a[WXL_MAP_LIGHT_SHARED_MAX], b[WXL_MAP_LIGHT_SHARED_MAX];
        uint32_t frameA = 0, frameB = 0;
        const uint32_t n = T().SharedLights(a, WXL_MAP_LIGHT_SHARED_MAX, &frameA);
        Check(n == 6 && frameA == S().FrameNumber(),
              "shared: the 6 lights within 220 yards of the camera, the frame's number given");
        Check(Near(a[0].position[0], 100.0f) && Near(a[1].position[0], 150.0f) && Near(a[5].position[0], 250.0f),
              "shared: nearest first, world positions");
        const uint32_t m = T().SharedLights(b, WXL_MAP_LIGHT_SHARED_MAX, &frameB);
        Check(m == n && frameB == frameA && std::memcmp(a, b, n * sizeof a[0]) == 0,
              "shared: every call of a frame gets the same lights");
        Check(T().SharedLights(b, 3, nullptr) == 3 && Near(b[2].position[0], 50.0f), "shared: at most `max`");
        S().Frame(0.5f, 1.0, {400, 0, 10});
        Check(T().SharedLights(b, WXL_MAP_LIGHT_SHARED_MAX, &frameB) == 2 && frameB == frameA + 1 && Near(b[0].position[0], 250.0f),
              "shared: the next frame's camera, the next frame's set (200 and 250 reach 220 yards of x = 400; 150 does not)");
        S().Frame(0.5f, 1.0, {5000, 0, 10});
        Check(T().SharedLights(b, WXL_MAP_LIGHT_SHARED_MAX, nullptr) == 0, "shared: no light near, none");
        Check(T().SharedLights(nullptr, 4, &frameB) == 0 && T().SharedLights(b, 0, nullptr) == 0,
              "shared: no output or no room: 0");

        std::vector<Record> crowd;
        for (uint32_t i = 0; i < 300; ++i)
            crowd.push_back(Point(i, static_cast<float>(i % 20), static_cast<float>(i / 20), 5, 1, 30));
        const File packed = MakeFile(crowd);
        Settle(packed, Quiet(), {10, 5, 5});
        S().Frame(0.5f, 1.0, {10, 5, 5});
        WXL_MapLightRows many[300];
        Check(T().SharedLights(many, 300, nullptr) == WXL_MAP_LIGHT_SHARED_MAX, "shared: never more than WXL_MAP_LIGHT_SHARED_MAX");
    }

    void LampQueries()
    {
        std::vector<Record> points = Line(6).points;
        File file = MakeFile(points, {Spot(900, 10, 10, 10, 40)}, {{50.0f, 50.0f, 2}});
        file.points[0].animation = 0;
        Settle(file);
        WXL_MapLightLamp lamps[8];
        uint32_t reached = 0;
        const float box[6] = {-5, -5, 0, 5, 5, 20};
        const uint32_t n = T().Lamps(box, lamps, 8, &reached);
        Check(n == 2 && reached == 2 && lamps[0].id == 100 && lamps[1].id == 900,
              "lamps: those touching the box, in the map's order (points, then spots)");
        const WXL_MapLightLamp& p = lamps[0];
        const Attenuation terms = Attenuate(2.0f, 30.0f);
        Check(p.position[0] == 0.0f && p.position[2] == 10.0f && p.end == 30.0f && p.start == 2.0f && Near(p.colour[0], 1.0f) &&
                  Near(p.colour[1], 200.0f / 255.0f) && Near(p.colour[2], 100.0f / 255.0f) && Near(p.constant, terms.constant) &&
                  p.linear == 0.0f && Near(p.quadratic, terms.quadratic) && p.flags == 0 && p.cosInner == 0.0f && p.direction[2] == 0.0f,
              "lamps: position, reach, start, colour times intensity, terms; a point has no flag and no cone");
        const Cone cone = SpotCone(file.spots[0]);
        Check((lamps[1].flags & WXL_MAP_LIGHT_LAMP_SPOT) != 0 && Near(lamps[1].direction[2], cone.direction.z) &&
                  Near(lamps[1].cosInner, cone.cosInner) && Near(lamps[1].cosOuter, cone.cosOuter) && lamps[1].end == 40.0f,
              "lamps: a spot is flagged, with its direction and cosines");
        Check(T().Lamps(box, nullptr, 8, &reached) == 0 && reached == 2, "lamps: no output counts what reaches");
        Check(T().Lamps(box, lamps, 1, &reached) == 1 && reached == 2 && lamps[0].id == 100,
              "lamps: at most `max`, the map's first");
        Check(T().Lamps(box, lamps, 0, &reached) == 0 && reached == 2, "lamps: no room: 0, the count still told");
        const float distant[6] = {5000, 5000, 0, 5010, 5010, 10};
        Check(T().Lamps(distant, lamps, 8, &reached) == 0 && reached == 0, "lamps: a box no light reaches: 0");
        // Colours of the frame are not in a lamp: the scale is the consumer's.
        Options o = Quiet();
        o.flicker = true;
        S().Configure(o);
        S().Frame(0.5f, 9.0, {0, 0, 10});
        WXL_MapLightLamp later[8];
        T().Lamps(box, later, 8, nullptr);
        Check(std::memcmp(lamps, later, sizeof lamps[0]) == 0,
              "lamps: the colour does not follow the frame (a flickering light's is its file's)");
        // The same order for the same box, whatever the cells.
        std::vector<Record> shuffled;
        for (uint32_t i = 0; i < 40; ++i)
            shuffled.push_back(Point(i, static_cast<float>((i * 7) % 40), static_cast<float>((i * 13) % 40), 5, 1, 30));
        Settle(MakeFile(shuffled));
        WXL_MapLightLamp all[40];
        const float wide[6] = {-100, -100, -10, 100, 100, 30};
        const uint32_t count = T().Lamps(wide, all, 40, nullptr);
        bool ascending = count == 40;
        for (uint32_t i = 0; i < count; ++i)
            ascending &= all[i].id == i;
        Check(ascending, "lamps: in the file's order");
    }

    void CppWrapper()
    {
        Settle(Line(6), Quiet(), {120, 0, 10});
        S().Frame(0.5f, 1.0, {120, 0, 10});
        const wxl::MapLight api(&T());
        WXL_MapLightRows a[8], b[8];
        uint32_t reached = 0, frame = 0;
        const float box[6] = {20, -5, 0, 80, 5, 20}, eye[3] = {1, 2, 3}, centre[3] = {120, 0, 10}, zero[3] = {0, 0, 0};
        Check(api.InBox(box, eye, a, 8, &reached) == T().LightsInBox(box, eye, b, 8, nullptr) && reached == 3 &&
                  std::memcmp(a, b, 3 * sizeof a[0]) == 0,
              "the wrapper: InBox is LightsInBox");
        Check(api.InChunk(box, eye, a, 8) == 3 && api.Near(centre, 80.0f, zero, a, 8) == 4 && api.Shared(a, 8, &frame) == 6 &&
                  frame == S().FrameNumber(),
              "the wrapper: InChunk, Near and Shared");
        WXL_MapLightLamp lamps[8];
        Check(api.Lamps(box, lamps, 8) == 3 && api.Lamps(box, nullptr, 0, &reached) == 0 && reached == 3,
              "the wrapper: Lamps, counting with no output");
        Check(api.ColourScale() == 1.0f && api.LightCount() == 6 && api.Generation() == T().Generation() && api.ColourStamp() == T().ColourStamp() &&
                  api.Table() == &T(),
              "the wrapper: the scale, the count, the stamps, the table");
    }
}

int main()
{
    Contract();
    Absent();
    MadeMap();
    FrameColours();
    BoxQueries();
    ChunkQueries();
    TerrainSkip();
    NearQueries();
    SharedQueries();
    LampQueries();
    CppWrapper();
    return check::Finish();
}
