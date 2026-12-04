// SPDX-License-Identifier: GPL-3.0-or-later
// The draws' lights chosen among the map's (see MapLightSelect.hpp).

#include "maplight/MapLightSelect.hpp"

#include "maplight/State.hpp"

#include <wxl/Log.hpp>
#include <wxl/offsets/CM2Model.hpp>
#include <wxl/offsets/CM2Scene.hpp>
#include <wxl/offsets/CMapRenderChunk.hpp>
#include <wxl/offsets/CWorldScene.hpp>
#include <wxl/offsets/World.hpp>

#include <intrin.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace scene::maplight
{
    namespace
    {
        namespace off = wxl::offsets;

        /// How many calls of each kind's marked functions run now (a call may hold another: a function that lights draws of
        /// several kinds).
        int g_depth[kKinds] = {};

        /// The world's scene (World::s_m2Scene).
        void* WorldScene() { return *reinterpret_cast<void* const*>(off::World::s_m2Scene); }

        /// A draw's kind from the marked function the selection runs in. A liquid's lights are asked from a function the SDK does
        /// not name, so they are counted as other.
        Kind CurrentKind()
        {
            for (Kind k : {Kind::Terrain, Kind::Model, Kind::Group, Kind::Clutter})
                if (g_depth[static_cast<size_t>(k)] > 0)
                    return k;
            return Kind::Other;
        }

        uint64_t Ticks(bool timed) { return timed ? __rdtsc() : 0; }

        template <class CallT>
        void OnSelect(CallT& call)
        {
            State& state = State::Instance();
            auto* lighting = reinterpret_cast<Lighting*>(static_cast<uintptr_t>(call.template Arg<2>()));
            // Only the world's scene, only while lights are made: any other scene is the client's alone.
            if (!state.Active() || !lighting || !ForWorld(call.template Arg<0>(), WorldScene()))
            {
                call.Original();
                return;
            }
            const bool timed = state.Config().cost;
            const uint64_t tStart = Ticks(timed);
            const Kind kind = CurrentKind();
            const size_t kk = static_cast<size_t>(kind);
            call.Original();
            const uint64_t tClient = Ticks(timed);
            Cost& cost = state.CostCounts();
            // A terrain chunk the terrain reads every map light for (LightsInChunk) never reads the 4 chosen here: the choice
            // is left out and the client's own lights stand as its selection gave them.
            if (kind == Kind::Terrain && state.SkipsTerrainChoice())
            {
                state.CountTerrainSkip();
                if (timed)
                {
                    ++cost.calls[kk];
                    cost.client[kk] += tClient - tStart;
                }
                return;
            }
            Tally tally;
            const uint32_t candidates = state.Choose(*lighting, kind, tally);
            const uint64_t tChosen = Ticks(timed);
            state.NoteDraw(kind, *lighting, tally, candidates);
            std::string line;
            if (state.Probe(kind, *lighting, line))
                wxl::Log::Info("map lights probe: {}", line);
            if (timed)
            {
                const uint64_t tEnd = __rdtsc();
                ++cost.calls[kk];
                cost.client[kk] += tClient - tStart;
                cost.choice[kk] += tChosen - tClient;
                cost.rest[kk] += tEnd - tChosen;
            }
        }

        /// Marks `kind` raised while the function at `Address` runs.
        template <class Fn, auto Address>
        bool Mark(wxl::Interception& before, wxl::Interception& after, Kind kind)
        {
            const size_t k = static_cast<size_t>(kind);
            before = wxl::Intercept<Fn, Address>().Before([k](auto&) { ++g_depth[k]; });
            after = wxl::Intercept<Fn, Address>().After([k](auto&) { --g_depth[k]; });
            return before && after;
        }
    }

    void Hooks::Start()
    {
        m_select = wxl::Intercept<off::CM2Scene::SelectLightsFn, off::CM2Scene::SelectLights>().Replace(
            [](auto& call) { OnSelect(call); });
        if (!m_select)
            wxl::Log::Warn("map lights: the client's selection of a draw's lights could not be followed: no map light is given to "
                           "its draws");
        if (!Mark<off::CM2Model::SetupLightingFn, off::CM2Model::SetupLighting>(m_marks[0], m_marks[1], Kind::Model))
            wxl::Log::Warn("map lights: a model's lighting setup could not be followed: its draws are told by no kind");
        if (!Mark<off::CWorldScene::RenderMapObjDefGroupsFn, off::CWorldScene::RenderMapObjDefGroups>(m_marks[2], m_marks[3], Kind::Group))
            wxl::Log::Warn("map lights: the map object groups' draw could not be followed: its draws are told by no kind");
        if (!Mark<off::CMapRenderChunk::SetVertexShaderFn, off::CMapRenderChunk::SetVertexShader>(m_marks[4], m_marks[5], Kind::Terrain))
            wxl::Log::Warn("map lights: the terrain chunks' vertex program setup could not be followed: its draws are told by no kind");
        if (!Mark<off::CWorldScene::RenderDetailDoodadsFn, off::CWorldScene::RenderDetailDoodads>(m_marks[6], m_marks[7], Kind::Clutter))
            wxl::Log::Warn("map lights: the ground clutter's draw could not be followed: its draws are told by no kind");
        if (!Mark<off::CMapRenderChunk::RenderSetupFn, off::CMapRenderChunk::RenderSetup>(m_marks[8], m_marks[9], Kind::Terrain))
            wxl::Log::Warn("map lights: the terrain chunks' render setup could not be followed: its draws are told by no kind");
    }

    void ResetMarks()
    {
        for (int& d : g_depth)
            d = 0;
    }
}
