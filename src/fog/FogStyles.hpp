// SPDX-License-Identifier: GPL-3.0-or-later
// Fog styles: data that moves the retail height fog away from what the light row gives, chosen by map, zone, area or place.
// The style by default is the identity (the retail fog as the light row makes it). A style changes the light state's fog
// columns before the record is made (RetailFogModel.hpp RecordOf), so every number the fog state publishes is the styled
// fog's.
//
// The file (fog_styles.json beside the DLL, read again when it changes), version 1:
//
//   {"version": 1, "fadeSeconds": 2,
//    "default": "retail",
//    "styles": {"retail": {},
//               "tale": {"density": 1.6, "heightDensity": 2, "height": 15, "colour": [0.78, 0.72, 0.95], "colourMix": 0.5}},
//    "rules": [{"map": 2863, "style": "tale"},
//              {"map": 2863, "zone": 15120, "style": "tale"},
//              {"map": 2863, "area": 15121, "style": "retail"},
//              {"map": 2863, "center": [3612.8, -104.6], "radius": 120, "fade": 60, "style": "tale"}]}
//
// Choice at a point: the first "area" rule of the map whose id is the client's subzone, else the first "zone" rule whose id
// is its zone, else the first rule with the map alone, else "default"; then every "place" rule of the map (a circle, world
// x and y as the client's and the server's boundary file's) blended over it in the file's order, whole inside its radius,
// none past radius + fade (a smoothstep between). Members of a style that name a wall, a volumetric fog or a liquid fog
// (wall..., vfog..., liquidFog...) belong to the extension that draws them: they are skipped here without a note. Kept apart
// from the client so the tests read it.

#pragma once

#include <wxl/abi/Light.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace scene::fog::styles
{
    /// How a style moves the light state's fog. Every member at its default: the retail fog unchanged.
    struct Style
    {
        float density = 1.0f;          ///< FogDensity times this (the main fog's)
        float heightDensity = 1.0f;    ///< FogHeightDensity times this (the height fog's)
        float heightScaler = 1.0f;     ///< FogHeightScaler times this (how fast the height fog thins upward)
        float height = 0.0f;           ///< yards added to FogHeight (the height fog's plane)
        float start = 0.0f;            ///< yards added to MainFogStartDist (where the fog starts)
        float sunStrength = 1.0f;      ///< SunFogStrength times this
        float colour[3] = {};          ///< every fog colour moved toward this...
        float colourMix = 0.0f;        ///< ...by this share (0 none, 1 all)
        float heightColour[3] = {};    ///< the height fog's colours then moved toward this...
        float heightColourMix = 0.0f;  ///< ...by this share
    };

    /// Whether `s` leaves the fog as it is.
    bool Identity(const Style& s);

    /// `a` moved toward `b` by `w` (0: a, 1: b), member by member; the colours blended by their shares.
    Style Blend(const Style& a, const Style& b, float w);

    /// The style applied to a light state's fog columns (the colours that are black, which RecordOf reads as another colour,
    /// taken as that colour first).
    void Apply(const Style& s, WXL_LightState& state);

    struct Rule
    {
        enum Kind { Map, Zone, Area, Place } kind = Map;
        int32_t map = -1;
        uint32_t id = 0;                 ///< Zone, Area: the AreaTable id
        float x = 0.0f, y = 0.0f;        ///< Place: the circle's centre (world axes)
        float radius = 0.0f, fade = 0.0f;
        uint32_t style = 0;              ///< index in StyleSet::styles
    };

    struct StyleSet
    {
        std::vector<std::string> names;  ///< styles' names, by index
        std::vector<Style> styles;
        uint32_t defaultStyle = 0;
        std::vector<Rule> rules;
        float fadeSeconds = 2.0f;        ///< how long a change of style takes (a new rule, a new file)
        std::vector<std::string> notes;  ///< what was read but not understood (unknown keys), for the log
    };

    /// The set a file gives; false, with `error`, when it is not a version 1 style file (nothing kept then). An empty text
    /// is refused too. Without a "default", the identity is added as "retail".
    bool Parse(std::string_view text, StyleSet& out, std::string& error);

    /// Where the camera is: the map, the client's zone and subzone, the camera's world x and y.
    struct Where
    {
        int32_t map = -1;
        uint32_t zone = 0, area = 0;
        float x = 0.0f, y = 0.0f;
    };

    struct Choice
    {
        Style style;
        uint32_t base = 0;        ///< the style the area, zone, map or default gave
        int baseRule = -1;        ///< its rule (-1: the default)
        uint64_t key = 0;         ///< changes when another rule is chosen or a place starts or stops being blended
        std::string why;          ///< for the log
    };

    /// The style at `where` (see the file's head).
    Choice Choose(const StyleSet& set, const Where& where);

    /// A place's weight at `distance` yards from its centre: 1 inside the radius, 0 past radius + fade, a smoothstep between.
    float PlaceWeight(const Rule& rule, float distance);
}
