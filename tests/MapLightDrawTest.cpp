// SPDX-License-Identifier: GPL-3.0-or-later
// A draw's places filled again by the lights' choice (no client): the client's black lights and model lights given up, every
// map light reaching the draw offered and the best kept, spot lights left to the programs that read cones, the choice kept for a
// sphere, the draw's counts and the probe.

#include "Check.hpp"
#include "MapLightStateSupport.hpp"

#include <string>

namespace
{
    using check::Check;
    using namespace maplighttest;

    /// A client light as the client's lighting holds one.
    SceneLight Client(float x, float y, float level, bool model = false)
    {
        SceneLight l{};
        l.type = 1;
        l.visible = 1;
        l.position = {x, y, 10.0f};
        l.constant = 1.0f;
        l.quadratic = 0.01f;
        l.colour = {level, level, level};
        l.scene = model ? &l : nullptr;
        return l;
    }

    void DrawChoice()
    {
        File file = MakeFile(Line(8).points, {Spot(900, 0, 0, 10, 40)});
        Settle(file);
        const Pool& pool = *S().ActivePool();
        Lighting l{};
        l.centre = {100.0f, 0.0f, 10.0f};
        l.radius = 5.0f;
        SceneLight black = Client(100, 1, 0.0f), model = Client(100, 2, 0.8f, true), live = Client(100, 3, 0.8f);
        l.lights[0] = &black, l.lights[1] = &model, l.lights[2] = &live;
        l.count = 3;
        Tally tally;
        const uint32_t candidates = S().Choose(l, Kind::Model, tally);
        bool noneBlack = true, noneModel = true, mine = false, spotGiven = false;
        for (uint32_t i = 0; i < l.count; ++i)
        {
            noneBlack &= l.lights[i] != &black;
            noneModel &= l.lights[i] != &model;
            mine |= pool.Owns(l.lights[i]);
            spotGiven |= pool.Owns(l.lights[i]) && pool.spot[pool.IndexOf(l.lights[i])];
        }
        Check(tally.dark == 1 && tally.dropped == 1 && noneBlack && noneModel,
              "choice: the client's black light and its model light are given up");
        Check(mine && l.count >= 2 && l.count <= 4 && candidates == l.count && tally.offered >= 1,
              "choice: map lights offered and kept beside the client's live one");
        Check(!spotGiven, "choice: a spot light is never given to the client's lighting");
        // Each kept light scored as the choice scores it: the best first, each with its squared distance to the draw's centre.
        const auto scoreOf = [&](const SceneLight* light) {
            const float brightness = pool.Owns(light) ? pool.brightness[pool.IndexOf(light)] : Brightness(light->colour);
            return Score({light->position, {light->constant, light->linear, light->quadratic}, brightness}, l.centre, l.radius);
        };
        bool ordered = true, distances = true;
        for (uint32_t i = 0; i < l.count; ++i)
        {
            ordered &= i == 0 || scoreOf(l.lights[i - 1]) >= scoreOf(l.lights[i]);
            distances &= Near(l.distance[i], Distance2(l.lights[i]->position, l.centre), 1e-3f);
        }
        Check(ordered && distances, "choice: the light giving the draw the most first, each with its distance");

        // No client light: 4 of the 8 at most; kept for the sphere.
        Options keeping = Quiet();
        keeping.choiceKeep = true;
        S().Configure(keeping);
        S().Load("Test", &file);
        S().TakeMinute();
        Lighting a{}, b{};
        a.centre = b.centre = {120.0f, 0.0f, 10.0f};
        a.radius = b.radius = 130.0f;
        Tally ta, tb;
        S().Choose(a, Kind::Group, ta);
        S().Choose(b, Kind::Group, tb);
        const Minute minute = S().TakeMinute();
        bool same = a.count == b.count && a.count == 4;
        for (uint32_t i = 0; i < a.count; ++i)
            same &= a.lights[i] == b.lights[i] && a.distance[i] == b.distance[i];
        Check(a.count == 4 && tb.offered == ta.offered && ta.offered >= 5, "choice: at most 4 of the lights reaching a big draw");
        Check(same && minute.cost.given == 1,
              "MapLightChoiceKeep: the same sphere is given the choice kept, the same lights and distances");
        S().Load("Test", &file);
        S().TakeMinute();
        Lighting c{};
        c.centre = {120.0f, 0.0f, 10.0f};
        c.radius = 130.0f;
        Tally tc;
        S().Choose(c, Kind::Group, tc);
        Check(S().TakeMinute().cost.given == 0, "a map made again: nothing kept is given");
        keeping.choiceKeep = false;
        S().Configure(keeping);
        Lighting d{}, e{};
        d.centre = e.centre = {120.0f, 0.0f, 10.0f};
        d.radius = e.radius = 130.0f;
        Tally td, te;
        S().Choose(d, Kind::Group, td);
        S().Choose(e, Kind::Group, te);
        const Minute off = S().TakeMinute();
        Check(off.cost.given == 0 && off.cost.found[static_cast<size_t>(Kind::Group)] >= 1 && off.cost.checked >= 1 && off.cost.differing == 0,
              "MapLightChoiceKeep off with MapLightCost: nothing given, what keeping would do is counted and equal");

        S().NoteDraw(Kind::Group, e, te, 5);
        const Minute draws = S().TakeMinute();
        Check(draws.draws.draws == 1 && draws.draws.lit == 1 && draws.draws.kept == 4 && draws.draws.kindOver[static_cast<size_t>(Kind::Group)] == 1,
              "the draw's counts: a draw, lit, 4 map lights kept, offered more than 4");
    }

    void DrawProbing()
    {
        File file = MakeFile(Line(4).points);
        Options o = Quiet();
        o.probe = true;
        Settle(file, o, {100.0f, 0.0f, 10.0f});
        const Pool& pool = *S().ActivePool();
        Lighting a{}, b{};
        a.centre = b.centre = {100.0f, 0.0f, 10.0f};
        a.radius = b.radius = 5.0f;
        a.lights[0] = &pool.lights[0], a.count = 1;
        b.lights[0] = &pool.lights[1], b.count = 1;
        std::string line;
        S().Frame(0.5f, 1.0, {100.0f, 0.0f, 10.0f});
        Check(!S().Probe(Kind::Model, a, line), "probe: the first sight of a draw tells nothing");
        S().Frame(0.5f, 1.0, {100.0f, 0.0f, 10.0f});
        Check(S().Probe(Kind::Model, b, line) && line.find("changed") != std::string::npos && line.find("map #") != std::string::npos,
              "probe: the same sphere the next frame with other lights tells the change, with the lights' ids");
        const Minute minute = S().TakeMinute();
        Check(minute.probe.compared[static_cast<size_t>(Kind::Model)] == 1 && minute.probe.changed[static_cast<size_t>(Kind::Model)] == 1,
              "probe: one draw compared, one changed");
        o.probe = false;
        S().Configure(o);
        Check(!S().Probe(Kind::Model, b, line), "probe off: nothing");
    }
}

int main()
{
    DrawChoice();
    DrawProbing();
    return check::Finish();
}
