// SPDX-License-Identifier: GPL-3.0-or-later
// The fog styles (fog/FogStyles.hpp): the file read (and refused when it is not one), the style chosen by map, zone, area and
// place with its blend, a style applied to a light state, the identity leaving the record to the bit, and the members of the
// drawing side skipped without a note.

#include "Check.hpp"
#include "FogTestSupport.hpp"

#include "fog/FogStyles.hpp"
#include "fog/RetailFogModel.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    using check::Check;
    using namespace fogtest;
    using namespace scene::fog;
    using namespace scene::fog::styles;

    WXL_LightState Row()
    {
        WXL_LightState s{};
        s.valid = 1;
        s.paramsId = 6672;
        s.fogDensity = 8.0f;
        s.fogHeight = 120.0f;
        s.fogHeightScaler = 0.005f;
        s.fogHeightDensity = 3.0f;
        s.mainFogStartDist = 10.0f;
        s.sunFogStrength = 0.5f;
        s.skyFog = {0.4f, 0.5f, 0.6f};
        s.fogHeightColor = {0.2f, 0.3f, 0.4f};
        return s;
    }

    constexpr const char* kFile = R"({"version": 1, "fadeSeconds": 3,
      "default": "retail",
      "styles": {"retail": {},
                 "tale": {"density": 2, "heightDensity": 0.5, "height": 20, "start": -30, "colour": [1, 0, 1], "colourMix": 0.5},
                 "glade": {"heightColour": [0, 1, 0], "heightColourMix": 1, "sunStrength": 0},
                 "inn": {"density": 0.25}},
      "rules": [{"map": 2863, "style": "tale"},
                {"map": 2863, "zone": 15120, "style": "glade"},
                {"map": 2863, "area": 15121, "style": "inn"},
                {"map": 2863, "center": [100, 200], "radius": 50, "fade": 50, "style": "inn"},
                {"map": 1, "zone": 7, "style": "glade"}]})";

    void Read()
    {
        StyleSet set;
        std::string error;
        Check(Parse(kFile, set, error), "a version 1 file is read");
        Check(set.styles.size() == 4 && set.rules.size() == 5 && set.names[set.defaultStyle] == "retail" && Near(set.fadeSeconds, 3.0f),
              "its 4 styles, 5 rules, default and fade");
        Check(set.rules[3].kind == Rule::Place && Near(set.rules[3].x, 100.0f) && Near(set.rules[3].radius, 50.0f) && set.rules[1].kind == Rule::Zone &&
                  set.rules[2].kind == Rule::Area && set.rules[2].id == 15121,
              "the rules' kinds and numbers");
        Check(Near(set.styles[1].density, 2.0f) && Near(set.styles[1].start, -30.0f) && Near(set.styles[1].colourMix, 0.5f),
              "a style's members");

        const char* bad[] = {
            "",
            R"({"version": 2})",
            R"({"version": 1, "styles": {"a": {"density": "x"}}})",
            R"({"version": 1, "rules": [{"map": 1, "style": "nowhere"}]})",
            R"({"version": 1, "styles": {"a": {}}, "rules": [{"style": "a"}]})",
            R"({"version": 1, "styles": {"a": {}}, "rules": [{"map": 1, "zone": 3, "area": 4, "style": "a"}]})",
            R"({"version": 1, "styles": {"a": {}}, "rules": [{"map": 1, "center": [1, 2], "style": "a"}]})",
            R"({"version": 1, "default": "none"})",
            R"({"version": 1, "styles": {"a": {"colour": [1, 2]}}})",
        };
        int refused = 0;
        for (const char* text : bad) {
            StyleSet s;
            std::string e;
            if (!Parse(text, s, e) && !e.empty())
                ++refused;
            else
                std::printf("     not refused: %s\n", text);
        }
        Check(refused == static_cast<int>(sizeof bad / sizeof bad[0]), "files that are not style files are refused, with a reason");

        StyleSet bare;
        Check(Parse(R"({"version": 1, "styles": {"x": {"densty": 2}}})", bare, error) && bare.names[bare.defaultStyle] == "retail" &&
                  Identity(bare.styles[bare.defaultStyle]) && bare.notes.size() == 1,
              "without a default, the retail style added; an unknown key noted, not fatal");
        StyleSet clamped;
        Check(Parse(R"({"version": 1, "styles": {"x": {"density": 1000, "colourMix": -1}}})", clamped, error) &&
                  Near(clamped.styles[0].density, 100.0f) && clamped.styles[0].colourMix == 0.0f,
              "a style's numbers held to their ranges");
    }

    void Choosing()
    {
        StyleSet set;
        std::string error;
        Parse(kFile, set, error);
        Where w;
        w.map = 2863, w.zone = 1, w.area = 2, w.x = 1000.0f, w.y = 1000.0f;
        Choice c = Choose(set, w);
        Check(set.names[c.base] == "tale" && c.baseRule == 0 && Near(c.style.density, 2.0f), "on the map, its map rule");
        w.zone = 15120;
        c = Choose(set, w);
        Check(set.names[c.base] == "glade" && c.baseRule == 1, "in the zone, the zone rule over the map's");
        w.area = 15121;
        c = Choose(set, w);
        Check(set.names[c.base] == "inn" && c.baseRule == 2, "in the area, the area rule over the zone's");
        w.map = 0;
        c = Choose(set, w);
        Check(set.names[c.base] == "retail" && c.baseRule == -1 && Identity(c.style), "another map: the default");
        w.map = 1, w.zone = 7;
        c = Choose(set, w);
        Check(set.names[c.base] == "glade", "a zone rule of another map");

        // The place: whole inside its radius, half at the middle of its fade, none past it; over the map's style.
        w.map = 2863, w.zone = 1, w.area = 2;
        w.x = 100.0f, w.y = 230.0f;   // 30 yards from the centre
        const Choice in = Choose(set, w);
        w.y = 275.0f;                 // 75: the fade's middle
        const Choice mid = Choose(set, w);
        w.y = 320.0f;                 // 120: outside
        const Choice out = Choose(set, w);
        Check(Near(in.style.density, 0.25f) && Near(mid.style.density, 0.5f * (2.0f + 0.25f)) && Near(out.style.density, 2.0f),
              "a place: whole inside, half at the fade's middle (smoothstep 0.5), none outside");
        Check(in.key == mid.key && in.key != out.key, "the key changes when a place starts or stops being blended");
        Check(Near(mid.style.colourMix, 0.25f) && Near(mid.style.colour[0], 1.0f) && Near(mid.style.colour[1], 0.0f),
              "the colours blended by their shares");
    }

    void Applying()
    {
        // The identity leaves the state and so the record to the bit.
        WXL_LightState s = Row();
        Apply(Style{}, s);
        FogScene scene;
        scene.cameraZ = 100.0f;
        const FogRecord a = RecordOf(Row(), scene), b = RecordOf(s, scene);
        Check(std::memcmp(&a, &b, sizeof a) == 0, "the identity style leaves the record to the bit (the retail fog)");

        Style t;
        t.density = 2.0f, t.heightDensity = 0.5f, t.heightScaler = 3.0f, t.height = 20.0f, t.start = -30.0f, t.sunStrength = 0.0f;
        t.colour[0] = 1.0f, t.colour[1] = 0.0f, t.colour[2] = 1.0f, t.colourMix = 0.5f;
        t.heightColour[1] = 1.0f, t.heightColourMix = 0.5f;
        WXL_LightState u = Row();
        Apply(t, u);
        Check(Near(u.fogDensity, 16.0f) && Near(u.fogHeightDensity, 1.5f) && Near(u.fogHeightScaler, 0.015f) && Near(u.fogHeight, 140.0f) &&
                  u.mainFogStartDist == 0.0f && u.sunFogStrength == 0.0f,
              "the multipliers and offsets (the start never under 0)");
        // Sky (0.4, 0.5, 0.6) half toward (1, 0, 1): (0.7, 0.25, 0.8); EndFogColor black is the sky's, so the same.
        Check(Near(u.skyFog.r, 0.7f) && Near(u.skyFog.g, 0.25f) && Near(u.skyFog.b, 0.8f) && Near(u.endFogColor.r, 0.7f),
              "every fog colour moved toward the style's colour, a black one taken as the colour it stands for");
        // Height (0.2, 0.3, 0.4) -> (0.6, 0.15, 0.7) -> half toward (0, 1, 0): (0.3, 0.575, 0.35); its far colour (black: the
        // height colour) the same.
        Check(Near(u.fogHeightColor.r, 0.3f) && Near(u.fogHeightColor.g, 0.575f) && Near(u.fogHeightColor.b, 0.35f) &&
                  Near(u.endFogHeightColor.g, 0.575f),
              "the height colours then moved toward the height colour");

        // A blend of two styles is the blend of what they do (the columns are linear in the members).
        Style half = Blend(Style{}, t, 0.5f);
        WXL_LightState h = Row();
        Apply(half, h);
        const WXL_LightState r = Row();
        Check(Near(h.fogDensity, 0.5f * (r.fogDensity + u.fogDensity)) && Near(h.skyFog.g, 0.5f * (r.skyFog.g + u.skyFog.g)) &&
                  Near(h.fogHeight, 0.5f * (r.fogHeight + u.fogHeight)),
              "a style half way is half way between the two fogs");
    }

    /// Members of a style that shape the drawing of the fog (a wall, a volumetric fog, a liquid fog) are the drawing extension's:
    /// skipped without a note, whatever their values, while a misspelt member of the fog is noted.
    void DrawingSide()
    {
        StyleSet set;
        std::string error;
        const bool read = Parse(R"({"version": 1, "styles": {"x": {"density": 2, "wallNoise": "any", "vfogDensity": 0.5,
                                    "liquidFogNoise": [1], "wallWind": [1, 2, 3]}}})",
                                set, error);
        Check(read && set.notes.empty() && Near(set.styles[0].density, 2.0f), "wall, vfog and liquidFog members are skipped without a note");
        StyleSet typo;
        Check(Parse(R"({"version": 1, "styles": {"x": {"wallNoise": 1, "densty": 2}}})", typo, error) && typo.notes.size() == 1,
              "a misspelt member of the fog is noted");
    }
}

int main()
{
    Read();
    Choosing();
    Applying();
    DrawingSide();
    return check::Finish();
}
