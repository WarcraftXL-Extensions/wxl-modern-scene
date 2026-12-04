// SPDX-License-Identifier: GPL-3.0-or-later
// The map lights as the scene holds them: the pool made for the map the world is on, the colours of the frame, what the
// service answers, how a draw's places are filled again, and the counts the log tells. No client code and no log: the DLL
// feeds it (the file read, the frame's clock and camera) and tells what it counted; the tests run it on made-up files.
// Everything here runs on the render thread.

#pragma once

#include "maplight/Kept.hpp"
#include "maplight/Kind.hpp"
#include "maplight/LightFile.hpp"
#include "maplight/LightGrids.hpp"
#include "maplight/LightMath.hpp"
#include "maplight/Pool.hpp"
#include "maplight/Probe.hpp"

#include <wxl/abi/MapLight.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace scene::maplight
{
    /// The MapLightSettings values the state follows.
    struct Options
    {
        bool flicker = true;
        bool probe = false;
        bool terrainSkipChoice = true;
        bool cost = true;
        bool choiceKeep = false;
        bool terrainKeep = true;

        bool operator==(const Options&) const = default;
    };

    /// What a map's lights were made from, for the log line.
    struct MapInfo
    {
        std::string name;
        bool hasFile = false;
        uint32_t version = 0;
        size_t points = 0, spots = 0, animations = 0;
        size_t made = 0;
        uint32_t animated = 0;
        uint32_t skipped[static_cast<size_t>(Skip::Count)] = {};
        uint32_t cellShift = 0; ///< the lights' grid has cells of 20 * 2^cellShift yards a side
    };

    /// What a choice for a draw left out and offered.
    struct Tally
    {
        uint32_t dark = 0;    ///< client lights given up for their black colour
        uint32_t dropped = 0; ///< client model lights left out
        uint32_t offered = 0; ///< map lights offered
    };

    /// A draw count: since the last line, and since the map was loaded.
    struct DrawCount
    {
        uint64_t draws = 0, lit = 0, kept = 0, full = 0, clientKept = 0, clientDark = 0, modelDropped = 0, offered = 0;
        uint64_t kindDraws[kKinds] = {}, kindFull[kKinds] = {}, kindOver[kKinds] = {}, kindLeft[kKinds] = {};
    };

    /// The minute's processor time by part (ticks of a counter the DLL reads) and what the keeping did.
    struct Cost
    {
        uint64_t frames = 0;
        /// The draws' lights, by kind: calls timed, the client's function below our hook, our choice after it, the rest.
        uint64_t calls[kKinds] = {}, client[kKinds] = {}, choice[kKinds] = {}, rest[kKinds] = {};
        uint64_t colours = 0;      ///< writing the colours
        uint64_t colourFrames = 0; ///< frames whose colours were written
        /// The kept choices, by kind: choices with a client light left (never kept), choices among the map lights alone, of
        /// them those whose sphere had a choice kept; in all: kept ones given, kept ones chosen again to compare, those
        /// differing, the stamp's changes.
        uint64_t withClient[kKinds] = {}, alone[kKinds] = {}, found[kKinds] = {};
        uint64_t given = 0, checked = 0, differing = 0, stamps = 0;
    };

    /// The service's minute: calls, lights given, calls with more reaching than asked, time in nanoseconds.
    struct Served
    {
        uint64_t calls = 0, lights = 0, truncated = 0, nanos = 0, worst = 0;
    };

    /// The terrain's chunk queries of the minute and the keeping of their answers.
    struct ChunkCount
    {
        uint64_t chunks = 0, lights = 0, maxLights = 0, truncated = 0;
        uint64_t given = 0, made = 0, past = 0, checked = 0, differing = 0;
        uint64_t skipped = 0; ///< terrain choices left unmade (MapLightTerrainSkipChoice)
    };

    /// Everything the log tells once a minute.
    struct Minute
    {
        DrawCount draws;
        Cost cost;
        Served served;
        ChunkCount chunks;
        ProbeCount probe;
        uint64_t replaced = 0, groundReplaced = 0; ///< kept answers pushed out of a full bucket
    };

    /// One kept answer in this many given is worked out again and compared (the log counts those differing). Assumed: often
    /// enough to tell within a minute, 0.4% of the work the keeping saves.
    inline constexpr uint32_t kCheckEvery = 256;

    /// A terrain choice is left unmade only while the terrain asked the chunk query within this many world frames.
    inline constexpr uint32_t kChunkRecent = 30;

    class State
    {
    public:
        /// The one the service and the hooks use.
        static State& Instance();

        // --- The map ---------------------------------------------------------------------------------------------------

        void Configure(const Options& options);
        const Options& Config() const { return m_config; }

        /// The world is on `name` (the map's directory): its lights made from `file` (null: it has none), or found made
        /// already with the same rule. Generation changes.
        MapInfo Load(const std::string& name, const File* file);

        /// The world has no map: no lights are given. Generation changes.
        void Unload();

        bool Active() const { return m_pool != nullptr; }
        const std::string& MapName() const { return m_name; }
        const Pool* ActivePool() const { return m_pool; }
        bool Loaded() const { return m_loaded; }

        // --- The frame ------------------------------------------------------------------------------------------------

        /// A world frame begins: the scale from the day's progression, the colours written (the flicker from `seconds`),
        /// the world camera kept for the queries that follow. Returns whether the colours were written.
        bool Frame(float dayProgression, double seconds, const Vec3& camera);

        uint32_t FrameNumber() const { return m_frame; }

        // --- The service ---------------------------------------------------------------------------------------------

        uint32_t LightsInBox(const float box[6], const float camera[3], WXL_MapLightRows* out, uint32_t max, uint32_t* reached);
        uint32_t LightsInChunk(const float box[6], const float camera[3], WXL_MapLightRows* out, uint32_t max, uint32_t* reached);
        uint32_t LightsNear(const float centre[3], float radius, const float origin[3], WXL_MapLightRows* out, uint32_t max,
                            uint32_t* reached);
        uint32_t SharedLights(WXL_MapLightRows* out, uint32_t max, uint32_t* frame);
        uint32_t Lamps(const float box[6], WXL_MapLightLamp* out, uint32_t max, uint32_t* reached);
        float ColourScale() const { return m_pool ? m_scale : 0.0f; }
        uint32_t Generation() const { return m_generation; }
        uint32_t ColourStamp() const { return m_colourStamp; }
        uint32_t LightCount() const { return m_pool ? static_cast<uint32_t>(m_pool->Size()) : 0u; }

        // --- The client's draws ----------------------------------------------------------------------------------------

        /// A terrain choice is left to the terrain's own query (MapLightTerrainSkipChoice, and the terrain asked it lately).
        bool SkipsTerrainChoice() const;

        /// The draw's places filled again: the client's kept lights (black ones and model ones left out) and every map light
        /// whose reach touches the sphere, the most each gives the draw first. A choice among the map lights alone is kept for
        /// the sphere (MapLightChoiceKeep, or told what keeping would do with MapLightCost). Returns the candidates.
        uint32_t Choose(Lighting& lighting, Kind kind, Tally& tally);

        /// The draw's counts, the probe's note.
        void NoteDraw(Kind kind, const Lighting& lighting, const Tally& tally, uint32_t candidates);
        /// With MapLightProbe: draw `lighting` against the same draw the frame before; the line to tell, when there is one.
        bool Probe(Kind kind, const Lighting& lighting, std::string& line);

        /// A terrain choice was left unmade.
        void CountTerrainSkip() { ++m_chunkCount.skipped; }

        /// Time the DLL measured, added to the minute's cost by kind.
        Cost& CostCounts() { return m_cost; }

        // --- The counts ---------------------------------------------------------------------------------------------

        /// The draws counted since the map was loaded (or last asked), then zeroed.
        DrawCount TakeMapDraws()
        {
            const DrawCount out = m_mapDraws;
            m_mapDraws = {};
            return out;
        }
        /// The minute's counts, then zeroed.
        Minute TakeMinute();

    private:
        void NextChoiceStamp();
        bool Colours(double seconds);
        /// The lights of the pool whose reach touches `box`, into m_picks; the count reaching. With more than `max` they are
        /// ranked by what they give the box and cut to `max`.
        uint32_t Gather(const Box& box, uint32_t max);
        WXL_MapLightRows RowsOf(size_t index, const Vec3& origin) const;
        void NoteServed(uint64_t nanos, uint32_t lights, bool truncated);

        Options m_config;
        std::map<std::string, std::vector<std::unique_ptr<Pool>>> m_pools;
        Pool* m_pool = nullptr; ///< the lights the draws and the service are given; null: none
        std::string m_name;
        bool m_loaded = false;
        std::vector<Animation> m_animations;
        uint32_t m_animated = 0;

        uint32_t m_frame = 0;
        Vec3 m_camera{};
        float m_scale = 1.0f;
        bool m_scaleKnown = false;
        uint32_t m_generation = 0;
        uint32_t m_choiceStamp = 1; ///< what a kept choice depends on beside its sphere (never 0)
        uint32_t m_colourStamp = 1;
        const Pool* m_coloured = nullptr;
        float m_colouredScale = -1.0f;
        bool m_colouredFlicker = false;
        uint32_t m_colouredGeneration = 0;

        ChoiceTable m_choices;
        GroundTable m_grounds;
        uint32_t m_choiceGiven = 0, m_groundGiven = 0;
        bool m_chunkSeen = false;
        uint32_t m_chunkFrame = 0;

        std::vector<Pick> m_picks;
        std::vector<uint32_t> m_indices;
        std::vector<WXL_MapLightRows> m_shared;
        uint32_t m_sharedFrame = 0, m_sharedGeneration = 0;
        bool m_sharedMade = false;

        DrawProbe m_probe;
        DrawCount m_draws, m_mapDraws;
        Cost m_cost;
        Served m_served;
        ChunkCount m_chunkCount;
    };
}
