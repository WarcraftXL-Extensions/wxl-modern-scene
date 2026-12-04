// SPDX-License-Identifier: GPL-3.0-or-later
// The answers kept from one frame to the next (maplight/Kept.hpp) against the same answers worked out again: the table's own
// rules (found by its four floats' bits under a stamp, the place of a new answer), and a draw's choice and a chunk's lights on
// made-up lights and on the real files' (WXL_MAP_LIGHTS: light file paths, ';' between).

#include "Check.hpp"
#include "MapLightTestSupport.hpp"

#include "maplight/Kept.hpp"
#include "maplight/LightGrids.hpp"
#include "maplight/LightMath.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace
{
    using check::Check;
    using namespace maplighttest;

    /// A map's lights as the scene makes them: places, reaches, terms, made brightness.
    struct Lights
    {
        std::vector<Vec3> at;
        std::vector<float> ends, brightness;
        std::vector<Attenuation> terms;
        std::vector<uint8_t> spot;
        ReachGrid reach;
    };

    Lights Make(const File& f)
    {
        Lights out;
        for (const auto* list : {&f.points, &f.spots})
            for (const Record& r : *list)
            {
                if (Rule(r, true) != Skip::None)
                    continue;
                out.at.push_back(r.position);
                out.ends.push_back(r.attenuationEnd);
                out.terms.push_back(Attenuate(r.attenuationStart, r.attenuationEnd));
                out.brightness.push_back(Brightness(Colour(r, 1.0f)));
                out.spot.push_back(r.spot ? 1 : 0);
            }
        out.reach.Build(out.at, out.ends);
        return out;
    }

    Lights MadeUp()
    {
        Random unit(777u);
        File f;
        for (uint32_t i = 0; i < 600; ++i)
        {
            Record r;
            r.id = i;
            r.r = static_cast<uint8_t>(40 + unit(0, 1) * 200), r.g = static_cast<uint8_t>(40 + unit(0, 1) * 200);
            r.b = static_cast<uint8_t>(40 + unit(0, 1) * 200);
            r.position = {unit(-300, 300), unit(-300, 300), unit(0, 40)};
            r.attenuationEnd = 3.0f + unit(0, 60);
            r.attenuationStart = r.attenuationEnd * unit(0, 0.5f);
            r.intensity = 0.5f + unit(0, 3);
            r.spot = i % 5 == 0;
            (r.spot ? f.spots : f.points).push_back(r);
        }
        return Make(f);
    }

    /// The choice for a draw with no client light left: every point light whose reach touches the sphere, scored by its made
    /// brightness times the scale, the 4 best.
    KeptChoice ChooseAlone(const Lights& l, const Vec3& c, float r, float scale)
    {
        static std::vector<Pick> picks;
        picks.clear();
        uint32_t offered = 0;
        l.reach.Query(c, r, [&](uint32_t i) {
            if (l.spot[i] || !Reaches(l.at[i], l.ends[i], c, r))
                return;
            ++offered;
            picks.push_back({&l.at[i], Score({l.at[i], l.terms[i], l.brightness[i] * scale}, c, r), Distance2(l.at[i], c)});
        });
        const uint32_t keep = KeepBest(picks, 4);
        KeptChoice out;
        out.count = static_cast<uint8_t>(keep);
        out.offered = static_cast<uint16_t>(offered);
        for (uint32_t i = 0; i < keep; ++i)
        {
            out.light[i] = static_cast<uint16_t>(static_cast<const Vec3*>(picks[i].light) - l.at.data());
            out.distance2[i] = picks[i].distance2;
        }
        return out;
    }

    /// The lights of a chunk's ground box, in the order the grid gives them; false when more reach it than are kept.
    bool GroundOf(const Lights& l, const Box& box, KeptGround& out)
    {
        const Vec3 c{(box.b.x + box.t.x) * 0.5f, (box.b.y + box.t.y) * 0.5f, (box.b.z + box.t.z) * 0.5f};
        std::vector<uint16_t> got;
        l.reach.Query(c, std::max(box.t.x - box.b.x, box.t.y - box.b.y) * 0.5f, [&](uint32_t i) {
            if (ReachesBox(l.at[i], l.ends[i], box))
                got.push_back(static_cast<uint16_t>(i));
        });
        if (got.size() > kKeptGroundLights)
            return false;
        out = KeptGround{};
        out.low = box.b.z, out.high = box.t.z;
        out.count = static_cast<uint16_t>(got.size());
        std::copy(got.begin(), got.end(), out.light);
        return true;
    }

    /// The kept answers on one map's lights: every sphere and square asked again, in another order and between other askings,
    /// is given the answer worked out afresh then.
    void KeptOn(const std::string& name, const Lights& l)
    {
        Random unit(4242u);
        struct Sphere
        {
            float v[4];
        };
        // Draws around the lights: models (a few yards), groups (tens to hundreds), some far off.
        std::vector<Sphere> spheres;
        for (uint32_t k = 0; k < 3000; ++k)
        {
            const Vec3& by = l.at[static_cast<size_t>(unit(0, 1) * static_cast<float>(l.at.size() - 1))];
            const float radius = k % 3 == 0 ? 1.0f + unit(0, 8) : k % 3 == 1 ? 10.0f + unit(0, 50) : 40.0f + unit(0, 160);
            const float spread = k % 11 == 0 ? 900.0f : 60.0f;
            spheres.push_back({{by.x + (unit(0, 1) - 0.5f) * spread, by.y + (unit(0, 1) - 0.5f) * spread,
                                by.z + (unit(0, 1) - 0.5f) * 30.0f, radius}});
        }
        ChoiceTable table;
        const float scale = 0.73f;
        uint32_t frame = 1, lit = 0, most = 0;
        for (const Sphere& s : spheres)
        {
            const KeptChoice now = ChooseAlone(l, {s.v[0], s.v[1], s.v[2]}, s.v[3], scale);
            lit += now.count ? 1 : 0;
            most = std::max<uint32_t>(most, now.offered);
            table.Store(s.v, 7, frame) = now;
        }
        // Asked again backwards, every third first, a frame later: the kept answer against the one worked out now.
        uint32_t found = 0, same = 0, stale = 0;
        ++frame;
        for (int pass = 0; pass < 3; ++pass)
            for (size_t k = spheres.size(); k-- > 0;)
            {
                if (static_cast<int>(k % 3) != pass)
                    continue;
                const Sphere& s = spheres[k];
                const KeptChoice* kept = table.Find(s.v, 7, frame);
                const KeptChoice now = ChooseAlone(l, {s.v[0], s.v[1], s.v[2]}, s.v[3], scale);
                found += kept ? 1 : 0;
                same += kept && *kept == now ? 1 : 0;
                stale += table.Find(s.v, 8, frame) ? 1 : 0;
            }
        const uint64_t replaced = table.TakeReplaced();
        std::printf("%s: kept choices: %zu spheres (%u lit, %u lights offered at most), %u found again, %u the same, %llu pushed out\n",
                    name.c_str(), spheres.size(), lit, most, found, same, static_cast<unsigned long long>(replaced));
        Check(found == same && found > 0, (name + ": a kept choice is the choice worked out again (lights, order, distances, count)").c_str());
        Check(found + replaced >= spheres.size() && replaced * 100 < spheres.size(),
              (name + ": every sphere kept is found again, under 1% pushed out of 16384 places").c_str());
        Check(stale == 0 && lit > 0, (name + ": no choice is given under another stamp (other lights, another scale)").c_str());

        // Chunks: 33.33-yard squares around the lights, heights some yards about the light's.
        GroundTable grounds;
        struct ChunkAt
        {
            Box box;
            float square[4];
        };
        std::vector<ChunkAt> chunks;
        const float side = 100.0f / 3.0f;
        std::set<std::pair<int, int>> seen;
        for (uint32_t k = 0; k < 4000 && chunks.size() < 1200; ++k)
        {
            const Vec3& by = l.at[static_cast<size_t>(unit(0, 1) * static_cast<float>(l.at.size() - 1))];
            const int cx = static_cast<int>(std::floor((by.x + (unit(0, 1) - 0.5f) * 120.0f) / side));
            const int cy = static_cast<int>(std::floor((by.y + (unit(0, 1) - 0.5f) * 120.0f) / side));
            if (!seen.insert({cx, cy}).second)
                continue;
            const float low = by.z - 4.0f - unit(0, 20);
            ChunkAt c;
            c.box = {{static_cast<float>(cx) * side, static_cast<float>(cy) * side, low},
                     {static_cast<float>(cx + 1) * side, static_cast<float>(cy + 1) * side, low + 2.0f + unit(0, 40)}};
            c.square[0] = c.box.b.x, c.square[1] = c.box.b.y, c.square[2] = c.box.t.x, c.square[3] = c.box.t.y;
            chunks.push_back(c);
        }
        uint32_t keptChunks = 0, past = 0;
        for (const ChunkAt& c : chunks)
        {
            KeptGround now;
            if (GroundOf(l, c.box, now))
            {
                grounds.Store(c.square, 3, frame) = now;
                ++keptChunks;
            }
            else
                ++past;
        }
        uint32_t groundFound = 0, groundSame = 0, pastFound = 0;
        ++frame;
        for (size_t k = chunks.size(); k-- > 0;)
        {
            const ChunkAt& c = chunks[k];
            const KeptGround* kept = grounds.Find(c.square, 3, frame);
            KeptGround now;
            const bool keepable = GroundOf(l, c.box, now);
            groundFound += kept ? 1 : 0;
            groundSame += kept && keepable && *kept == now ? 1 : 0;
            pastFound += kept && !keepable ? 1 : 0;
        }
        const uint64_t groundReplaced = grounds.TakeReplaced();
        std::printf("%s: kept grounds: %zu chunks, %u kept (%u reached by more than %u lights, never kept), %u found again, %u the "
                    "same, %llu pushed out\n",
                    name.c_str(), chunks.size(), keptChunks, past, kKeptGroundLights, groundFound, groundSame,
                    static_cast<unsigned long long>(groundReplaced));
        Check(groundFound == groundSame && groundFound > 0 && pastFound == 0,
              (name + ": a kept ground is the box and lights worked out again, in the same order").c_str());
        Check(groundFound + groundReplaced >= keptChunks, (name + ": every chunk kept is found again or was pushed out").c_str());

        // What a choice costs on this machine, worked out and found (told, not checked).
        using Clock = std::chrono::steady_clock;
        const auto t0 = Clock::now();
        uint32_t sink = 0;
        for (int round = 0; round < 20; ++round)
            for (const Sphere& s : spheres)
                sink += ChooseAlone(l, {s.v[0], s.v[1], s.v[2]}, s.v[3], scale).count;
        const auto t1 = Clock::now();
        for (int round = 0; round < 20; ++round)
            for (const Sphere& s : spheres)
            {
                const KeptChoice* kept = table.Find(s.v, 7, frame);
                sink += kept ? kept->count : 0;
            }
        const auto t2 = Clock::now();
        const double calls = 20.0 * static_cast<double>(spheres.size());
        std::printf("%s: a choice worked out %.3f us, found kept %.3f us (this machine, %u)\n", name.c_str(),
                    std::chrono::duration<double, std::micro>(t1 - t0).count() / calls,
                    std::chrono::duration<double, std::micro>(t2 - t1).count() / calls, sink);
    }

    /// The table itself: found by the four floats' bits under a stamp, the place of a new answer.
    void Table()
    {
        KeptTable<int, 0> one; // a single bucket of four
        const float a[4] = {1.0f, 2.0f, 3.0f, 4.0f}, b[4] = {1.0f, 2.0f, 3.0f, 4.5f}, c[4] = {9.0f, 2.0f, 3.0f, 4.0f};
        const float d[4] = {1.0f, 8.0f, 3.0f, 4.0f}, e[4] = {1.0f, 2.0f, 7.0f, 4.0f};
        const float zero[4] = {0.0f, 2.0f, 3.0f, 4.0f}, minusZero[4] = {-0.0f, 2.0f, 3.0f, 4.0f};
        Check(one.Find(a, 1, 1) == nullptr, "kept: nothing found in an empty table");
        one.Store(a, 1, 1) = 10;
        Check(one.Find(a, 1, 2) && *one.Find(a, 1, 2) == 10, "kept: an answer is found by its four floats under its stamp");
        Check(one.Find(a, 2, 2) == nullptr, "kept: not under another stamp");
        Check(one.Find(b, 1, 2) == nullptr, "kept: not for another fourth float");
        one.Store(zero, 1, 2) = 5;
        Check(one.Find(minusZero, 1, 2) == nullptr && one.Find(zero, 1, 2),
              "kept: the floats are compared bit for bit (0 is not -0)");
        one.Store(a, 1, 3) = 11;
        Check(*one.Find(a, 1, 3) == 11 && one.TakeReplaced() == 0,
              "kept: the same key's answer written over, nothing pushed out");
        // The bucket filled (a, zero, b, c), a and b used last: d takes the place of the one used longest ago (zero).
        one.Store(b, 1, 4) = 20;
        one.Store(c, 1, 5) = 30;
        one.Find(a, 1, 6);
        one.Store(d, 1, 7) = 40;
        Check(one.Find(zero, 1, 7) == nullptr && one.Find(a, 1, 7) && one.Find(b, 1, 7) && one.Find(c, 1, 7) && one.Find(d, 1, 7) &&
                  one.TakeReplaced() == 1,
              "kept: a full bucket gives up the answer used longest ago");
        // An answer of another stamp goes first, whatever its age.
        one.Store(e, 2, 8) = 50;
        Check(one.TakeReplaced() == 0 && one.Find(e, 2, 8) && *one.Find(e, 2, 8) == 50,
              "kept: a new stamp's answer takes the place of an old stamp's, nothing live pushed out");
        one.Store(a, 2, 9) = 60;
        Check(one.TakeReplaced() == 0 && *one.Find(a, 2, 9) == 60 && one.Find(e, 2, 9),
              "kept: the old stamp's answers give their places first, none of the new stamp pushed out");
        one.Clear();
        Check(one.Find(a, 2, 9) == nullptr && one.Find(e, 2, 9) == nullptr, "kept: cleared");

        KeptChoice x, y;
        x.count = y.count = 2, x.offered = y.offered = 7;
        x.light[0] = y.light[0] = 3, x.light[1] = y.light[1] = 9, x.distance2[0] = y.distance2[0] = 1.5f, x.distance2[1] = y.distance2[1] = 2.5f;
        x.light[2] = 100; // past the count: not part of the choice
        Check(x == y, "kept: two choices are the same by their count, offered, lights and distances");
        y.light[1] = 8;
        Check(!(x == y), "kept: another light is another choice");
        y.light[1] = 9, y.distance2[1] = 2.5000002f;
        Check(!(x == y), "kept: another distance is another choice");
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
}

int main()
{
    Table();
    KeptOn("made-up lights", MadeUp());
    for (const std::string& path : Split(std::getenv("WXL_MAP_LIGHTS")))
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            continue; // MapLightsTest tells it
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        KeptOn(path.substr(path.find_last_of("/\\") + 1), Make(Parse(bytes)));
    }
    return check::Finish();
}
