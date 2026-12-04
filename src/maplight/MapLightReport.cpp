// SPDX-License-Identifier: GPL-3.0-or-later
// The lines the map lights tell the log (see MapLightReport.hpp).

#include "maplight/MapLightReport.hpp"

#include <wxl/Log.hpp>

#include <format>
#include <string>

namespace scene::maplight::report
{
    namespace
    {
        const char* OnOff(bool on) { return on ? "on" : "off"; }

        uint64_t Sum(const uint64_t (&v)[kKinds])
        {
            uint64_t sum = 0;
            for (uint64_t x : v)
                sum += x;
            return sum;
        }

        double Per(uint64_t value, uint64_t of) { return of ? static_cast<double>(value) / static_cast<double>(of) : 0.0; }

        void DrawLines(const Minute& m, const State& state)
        {
            const DrawCount& c = m.draws;
            if (!state.Active() || !c.draws)
                return;
            wxl::Log::Info("map lights: last minute: {} draws asked the client for lights, {} kept a map light ({:.1f}%), {:.2f} map "
                           "lights kept per lit draw ({:.2f} offered per draw), {} draws at 4 lights; {} client point lights kept, "
                           "{} black client lights given up, {} client model lights left out; lights chosen by what each gives "
                           "the draw",
                           c.draws, c.lit, 100.0 * Per(c.lit, c.draws), Per(c.kept, c.lit), Per(c.offered, c.draws), c.full,
                           c.clientKept, c.clientDark, c.modelDropped);
            std::string byKind;
            for (size_t k = 0; k < kKinds; ++k)
            {
                if (!c.kindDraws[k])
                    continue;
                byKind += std::format("{}{} {} ({} at 4 lights, {} offered more than 4, {} lights left out)", byKind.empty() ? "" : ", ",
                                      kKindName[k], c.kindDraws[k], c.kindFull[k], c.kindOver[k], c.kindLeft[k]);
            }
            wxl::Log::Info("map lights draws: last minute by kind: {}", byKind);
            if (!state.Config().probe)
                return;
            std::string kinds;
            for (size_t k = 0; k < kKinds; ++k)
            {
                if (!m.probe.compared[k])
                    continue;
                kinds += std::format("{}{} {} of {}", kinds.empty() ? "" : ", ", kKindName[k], m.probe.changed[k], m.probe.compared[k]);
            }
            wxl::Log::Info("map lights probe: last minute: draws lit again with the same sphere the next frame whose lights "
                           "changed: {}",
                           kinds.empty() ? "none compared" : kinds);
        }

        void CostLines(const Minute& m, const State& state, double microsPerTick)
        {
            const Cost& c = m.cost;
            const Options& o = state.Config();
            if (!state.Active() || !c.frames)
                return;
            const double frames = static_cast<double>(c.frames);
            if (o.cost && microsPerTick > 0.0)
            {
                const auto ms = [&](uint64_t ticks) { return microsPerTick * static_cast<double>(ticks) / 1000.0 / frames; };
                const double choice = ms(Sum(c.choice)), rest = ms(Sum(c.rest)), client = ms(Sum(c.client));
                const double service = static_cast<double>(m.served.nanos) / 1.0e6 / frames, colours = ms(c.colours);
                wxl::Log::Info("map lights cost: last minute, {} frames, ms a frame: {:.3f} ours in all: the draws' lights after the "
                               "client's own selection {:.3f} (our choice {:.3f}, our counts and the rest {:.3f}), the service "
                               "{:.4f}, the lights' colours {:.4f} (written on {} of the frames, the others unchanged); beside "
                               "ours, the client's selection below our hook {:.3f}; the measure's own time stamps are in these, "
                               "4 a draw",
                               c.frames, choice + rest + service + colours, choice + rest, choice, rest, service, colours,
                               c.colourFrames, client);
                std::string byKind;
                for (size_t k = 0; k < kKinds; ++k)
                {
                    if (!c.calls[k])
                        continue;
                    const double calls = static_cast<double>(c.calls[k]);
                    byKind += std::format("{}{} {:.1f} calls, {:.2f} / {:.2f} / {:.2f} us", byKind.empty() ? "" : "; ", kKindName[k],
                                          calls / frames, microsPerTick * static_cast<double>(c.client[k]) / calls,
                                          microsPerTick * static_cast<double>(c.choice[k]) / calls,
                                          microsPerTick * static_cast<double>(c.rest[k]) / calls);
                }
                wxl::Log::Info("map lights cost: the draws' lights by kind, a frame: calls, us a call (the client's selection / our "
                               "choice / our counts and the rest): {}",
                               byKind.empty() ? "none" : byKind);
            }
            if (!(o.choiceKeep || o.cost))
                return;
            const uint64_t alone = Sum(c.alone), found = Sum(c.found), withClient = Sum(c.withClient);
            const size_t places = ChoiceTable::kBuckets * ChoiceTable::kWays;
            if (o.choiceKeep)
                wxl::Log::Info("map lights cost: MapLightChoiceKeep on: last minute {} draws given the choice kept for their sphere "
                               "without choosing, {} chosen (a sphere not kept yet, or kept under other lights or another scale), "
                               "{} with a client light left chosen as before (never kept); of the kept ones {} chosen again to "
                               "compare (one in {}): {} differing; {} kept choices pushed out by another's ({} places), the lights "
                               "or their scale changed {} times",
                               c.given, alone - found, withClient, c.checked, kCheckEvery, c.differing, m.replaced, places, c.stamps);
            else
                wxl::Log::Info("map lights cost: MapLightChoiceKeep off: every draw's lights chosen again; what keeping would do: "
                               "of {} choices among the map lights alone (no client light left in the draw), {} had the very "
                               "sphere of a choice kept under the same lights and scale ({:.1f}%), {} of them the same lights, "
                               "distances and count, {} differing; {} choices with a client light left (never kept); {} kept "
                               "choices pushed out by another's ({} places), the lights or their scale changed {} times",
                               alone, found, 100.0 * Per(found, alone), c.checked - c.differing, c.differing, withClient, m.replaced,
                               places, c.stamps);
        }

        void ServiceLines(const Minute& m)
        {
            const Served& s = m.served;
            if (s.calls)
                wxl::Log::Info("map lights service: last minute: wxl.maplight asked {} times, {:.2f} lights given a call, {} calls "
                               "with more reaching than asked; {:.2f} us a call on average, at most {:.1f} ({:.1f} ms in the minute)",
                               s.calls, Per(s.lights, s.calls), s.truncated, static_cast<double>(s.nanos) / 1000.0 / static_cast<double>(s.calls),
                               static_cast<double>(s.worst) / 1000.0, static_cast<double>(s.nanos) / 1.0e6);
            const ChunkCount& c = m.chunks;
            if (c.chunks || c.skipped)
                wxl::Log::Info("map lights chunks: last minute: {} chunk queries (LightsInChunk), lights a chunk: {:.2f} on average, {} "
                               "at most ({} chunks past the asked count); MapLightTerrainKeep: {} chunks given the lights kept for "
                               "their square, {} worked out and kept, {} reached by more than {} lights worked out each time (never "
                               "kept), {} kept ones worked out again to compare (one in {}): {} differing, {} pushed out of a "
                               "full bucket; {} terrain choices left unmade (MapLightTerrainSkipChoice)",
                               c.chunks, Per(c.lights, c.chunks), c.maxLights, c.truncated, c.given, c.made, c.past,
                               kKeptGroundLights, c.checked, kCheckEvery, c.differing, m.groundReplaced, c.skipped);
        }
    }

    void MapMade(const MapInfo& info, const char* path, bool fileOk, bool flicker)
    {
        if (!info.hasFile)
        {
            wxl::Log::Info("map lights: map {}: no {}, no map lights", info.name, path);
            return;
        }
        if (!fileOk)
            wxl::Log::Warn("map lights: {} is cut or not a chunked file: its lights read up to there", path);
        wxl::Log::Info("map lights: map {} ({} v{}): {} point and {} spot lights read, {} animations; {} made as the client's point "
                       "lights ({} with an animation, flicker {}), left out: {} dark, {} without a range, {} off the map; given to "
                       "the world's draws by what each gives them{}",
                       info.name, path, info.version, info.points, info.spots, info.animations, info.made, info.animated, OnOff(flicker),
                       info.skipped[static_cast<size_t>(Skip::Dark)], info.skipped[static_cast<size_t>(Skip::Range)],
                       info.skipped[static_cast<size_t>(Skip::Position)],
                       info.cellShift ? " (grouped " + std::to_string(1u << info.cellShift) + " cells a side)" : "");
    }

    void MapLeft(State& state)
    {
        if (!state.Loaded() || !state.Active())
            return;
        const DrawCount c = state.TakeMapDraws();
        if (!c.draws)
            return;
        wxl::Log::Info("map lights: map {}: {} lights made; {} draws asked the client for lights, {} kept a map light, {} client point "
                       "lights kept, {} black client lights given up",
                       state.MapName(), state.ActivePool()->Size(), c.draws, c.lit, c.clientKept, c.clientDark);
    }

    void Configured(const Options& before, const Options& now, bool first)
    {
        if (first || now.cost != before.cost || now.choiceKeep != before.choiceKeep || now.terrainKeep != before.terrainKeep)
            wxl::Log::Info("map lights: MapLightCost {} (the processor time by part, a line a minute{}); MapLightChoiceKeep {} (a "
                           "draw's map lights {}); MapLightTerrainKeep {} (a chunk's ground box and the lights reaching it {})",
                           OnOff(now.cost), now.cost && !now.choiceKeep ? ", and what keeping the draws' choices would do" : "",
                           OnOff(now.choiceKeep),
                           now.choiceKeep ? "chosen once for its sphere and given again while the lights made and their scale stay, "
                                            "when no client light is left in the draw; one kept choice in 256 chosen again and compared"
                                          : "chosen again at each draw",
                           OnOff(now.terrainKeep),
                           now.terrainKeep ? "kept for its square, one in 256 worked out again and compared; the rows still made at "
                                             "each query, with the caller's camera and the frame's colours"
                                           : "worked out at each query");
        if (!first && now.terrainSkipChoice != before.terrainSkipChoice)
            wxl::Log::Info("map lights: MapLightTerrainSkipChoice {} -> {} (a terrain chunk's 4 lights {} while the terrain reads the "
                           "service)",
                           OnOff(before.terrainSkipChoice), OnOff(now.terrainSkipChoice),
                           now.terrainSkipChoice ? "not chosen among the map lights" : "chosen among the map lights, as for the other draws");
        if (first || now.probe != before.probe || now.flicker != before.flicker)
            wxl::Log::Info("map lights: a draw's lights chosen by what each gives the draw, every map light reaching it offered; the "
                           "client's model lights left out of the world's draws on a map with map lights; flicker {} "
                           "(MapLightFlicker), probe {} (MapLightProbe)",
                           OnOff(now.flicker), OnOff(now.probe));
    }

    void MinuteLines(const Minute& minute, const State& state, double microsPerTick)
    {
        DrawLines(minute, state);
        CostLines(minute, state, microsPerTick);
        ServiceLines(minute);
    }
}
