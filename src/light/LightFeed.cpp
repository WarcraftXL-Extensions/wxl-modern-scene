// SPDX-License-Identifier: GPL-3.0-or-later
// The client's light feed: see LightFeed.hpp. The client's Light and LightParams tables already hold the retail rows (the
// wxl-db2 extension joins them after the client's TransformLights); this file notes which records are the client's own,
// answers DayNight::LoadLightingBands for the retail sets from wxl.light, and adds the retail zone lights to the client's.

#include "light/LightFeed.hpp"

#include <wxl/Light.hpp>
#include "light/CurrentLight.hpp"
#include "light/LightBands.hpp"
#include "light/LightOrigin.hpp"
#include "light/ZoneLights.hpp"

#include <wxl/Log.hpp>
#include <wxl/offsets/DayNight.hpp>
#include <wxl/offsets/free/G.hpp>
#include <wxl/offsets/free/S.hpp>
#include <wxl/offsets/free/T.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace scene::light
{
    namespace
    {
        using LoadLightingBandsFn = void(__cdecl*)(int32_t time, CurrentLight* light, const LightParamsRec* params);
        using FindAndAddZoneLightFn = void(__cdecl*)(const float* position);

        namespace off = wxl::offsets;

        // The client's two tables (WowClientDB<T>). Their readers use +8 the count, +0xC the greatest id, +0x10 the least id,
        // +0x1C the records (one block) and +0x20 the by-id array. wxl/offsets does not carry these members.
        struct ClientDb
        {
            uintptr_t at;
            int32_t Count() const { return *reinterpret_cast<const int32_t*>(at + 0x08); }
            int32_t MaxId() const { return *reinterpret_cast<const int32_t*>(at + 0x0C); }
            int32_t MinId() const { return *reinterpret_cast<const int32_t*>(at + 0x10); }
            const uint8_t* Records() const { return *reinterpret_cast<const uint8_t* const*>(at + 0x1C); }
            const void* const* ById() const { return *reinterpret_cast<const void* const* const*>(at + 0x20); }
        };

        const wxl::Service<wxl::Light> g_service;
        const LightSettings* g_settings = nullptr;

        /// How many records each table held before the join: the client's own. Told by the Before handler of TransformLights.
        struct OwnRows
        {
            bool known = false;
            uint32_t lights = 0;
            uint32_t params = 0;
        };
        OwnRows g_own;

        bool g_absentTold = false;
        bool g_firstTold = false;
        bool g_missTold = false;
        uint64_t g_servedMs = 0;
        uint32_t g_servedParams = 0;

        uint64_t NowMs()
        {
            using namespace std::chrono;
            return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
        }

        bool On() { return g_settings && g_settings->LightFeed; }

        int32_t MapId() { return *reinterpret_cast<const int32_t*>(off::s_mapId); }

        uint32_t CountOf(const ClientDb& db) { return db.Count() > 0 && db.Records() ? static_cast<uint32_t>(db.Count()) : 0; }

        /// A table with the count of its own records: the noted one, or every record while no note was taken (none counts
        /// as added).
        template <class Rec>
        Joined<Rec> JoinedOf(uintptr_t table, uint32_t own)
        {
            const ClientDb db{table};
            Joined<Rec> joined;
            joined.records = reinterpret_cast<const Rec*>(db.Records());
            joined.count = CountOf(db);
            joined.own = g_own.known ? std::min(own, joined.count) : joined.count;
            return joined;
        }

        Joined<LightRec> Lights() { return JoinedOf<LightRec>(off::g_lightDB, g_own.lights); }
        Joined<LightParamsRec> Params() { return JoinedOf<LightParamsRec>(off::g_lightParamsDB, g_own.params); }

        /// Whether the retail rows light `map`: the maps of the added Light records, worked out again when the table changes.
        bool RetailMap(int32_t map)
        {
            static const LightRec* s_records = nullptr;
            static uint32_t s_count = ~0u;
            static std::vector<int32_t> s_maps;
            const Joined<LightRec> lights = Lights();
            if (lights.records != s_records || lights.count != s_count)
            {
                s_records = lights.records;
                s_count = lights.count;
                s_maps = RetailMaps(lights);
            }
            return std::binary_search(s_maps.begin(), s_maps.end(), map);
        }

        /// The Before handler of TransformLights: the tables hold only the client's own rows now, the retail ones join after.
        void NoteOwnRows()
        {
            if (g_own.known)
                return;
            g_own.lights = CountOf(ClientDb{off::g_lightDB});
            g_own.params = CountOf(ClientDb{off::g_lightParamsDB});
            g_own.known = true;
            wxl::Log::Info("light: the client's own rows noted before the retail ones join: {} Light, {} LightParams", g_own.lights,
                           g_own.params);
        }

        const LightParamsRec* ParamsById(const ClientDb& db, int32_t id)
        {
            if (!db.ById() || id < db.MinId() || id > db.MaxId())
                return nullptr;
            return static_cast<const LightParamsRec*>(db.ById()[id - db.MinId()]);
        }

        /// The map's lights as the client chose them (DayNight::LightLoad, at the map's load).
        uint32_t AreaLightCount() { return *reinterpret_cast<const uint32_t*>(off::DayNight::g_areaLightCount); }
        const LightRec* const* AreaLights() { return *reinterpret_cast<const LightRec* const* const*>(off::DayNight::g_areaLightData); }

        /// One line counting where the map's lights and their sets come from, and the map's global light (the client's
        /// first) described whole; told when the map or its lights change.
        void TellMapLights(int32_t mapId)
        {
            static int32_t s_map = -1;
            static const void* s_first = nullptr;
            static uint32_t s_count = 0;
            const uint32_t count = AreaLightCount();
            const LightRec* const* lights = AreaLights();
            if (!count || !lights || (mapId == s_map && lights[0] == s_first && count == s_count))
                return;
            s_map = mapId;
            s_first = lights[0];
            s_count = count;
            const bool retailMap = RetailMap(mapId);
            const Joined<LightRec> lightTable = Lights();
            const Joined<LightParamsRec> paramsTable = Params();
            const ClientDb paramsDb{off::g_lightParamsDB};
            const auto origin = [&](uint32_t id) {
                SetOrigin o;
                const LightParamsRec* rec = ParamsById(paramsDb, static_cast<int32_t>(id));
                o.added = paramsTable.Added(rec);
                o.retailBands = rec && RetailSet(o.added, retailMap);
                o.skyboxId = rec ? static_cast<uint32_t>(rec->m_lightSkyboxID) : 0;
                return o;
            };
            uint32_t made = 0, added = 0, sets = 0, addedSets = 0, retailBands = 0, skyboxes = 0;
            for (uint32_t i = 0; i < count; ++i)
            {
                if (!lights[i])
                    continue;
                ++made;
                added += lightTable.Added(lights[i]) ? 1 : 0;
                for (const int32_t id : lights[i]->m_lightParamsID)
                {
                    if (!id)
                        continue;
                    const SetOrigin o = origin(static_cast<uint32_t>(id));
                    ++sets;
                    addedSets += o.added ? 1 : 0;
                    retailBands += o.retailBands ? 1 : 0;
                    skyboxes += o.skyboxId ? 1 : 0;
                }
            }
            wxl::Log::Info("light: map {}: {} Lights ({} retail rows joined by wxl-db2, the others the client's Light.dbc), {} sets "
                           "({} retail LightParams rows, {} with their bands from the retail tables, {} with a skybox); the global one:",
                           mapId, made, added, sets, addedSets, retailBands, skyboxes);
            if (lights[0])
                wxl::Log::Info("{}", DescribeLight(mapId, *lights[0], lightTable.Added(lights[0]), origin));
        }

        /// The client's global light of the map: its clear-weather set.
        uint32_t GlobalSet()
        {
            const LightRec* const* lights = AreaLights();
            if (!AreaLightCount() || !lights || !lights[0])
                return 0;
            return static_cast<uint32_t>(lights[0]->m_lightParamsID[0]);
        }

        /// Answers LoadLightingBands for a retail set from the service. True: `light` is written and the client's function
        /// is skipped. False: the client's own function runs.
        bool ServeBands(int32_t time, CurrentLight* light, const LightParamsRec* params)
        {
            if (!On() || !light || !params)
                return false;
            const int32_t mapId = MapId();
            TellMapLights(mapId);
            const bool added = Params().Added(params);
            if (!RetailSet(added, RetailMap(mapId)))
                return false;
            const wxl::Light* service = g_service.Get();
            if (!service || !service->CanEvaluateParams())
            {
                if (!g_absentTold)
                {
                    g_absentTold = true;
                    wxl::Log::Warn("light: no wxl.light service with EvaluateParams (wxl-db2): the client's own bands");
                }
                return false;
            }

            CurrentLight made = *light;
            ClientFog fog;
            fog.calibrated = true;
            fog.farClip = *reinterpret_cast<const float*>(off::DayNight::g_dnInfo + off::DayNight::DNInfo::fields::m_farClip);
            fog.mode = *reinterpret_cast<const int*>(off::s_fogMode_D38ACC);
            // A set the retail rows gave has no band of the client's: its state is written even when it lights nothing.
            if (BandsFor(*service->Table(), time, *params, made, fog, added))
            {
                *light = made;
                const uint64_t now = NowMs();
                g_servedMs = now;
                g_servedParams = static_cast<uint32_t>(params->m_id);
                static LogGate s_fogGate;
                if (s_fogGate.Allow(g_servedParams, now))
                    wxl::Log::Info("light: fog of set {}: band end {:.1f} yd, start fraction {:.3f}, client rate {:.2f} (far clip {:.0f}, mode {})",
                                   params->m_id, made.m_fogEnd, made.m_fogStartMul,
                                   ClientFogRate(made.m_fogStartMul, made.m_fogEnd, fog.farClip), fog.farClip, fog.mode);
                if (!g_firstTold)
                {
                    g_firstTold = true;
                    wxl::Log::Info("light: LightParams {} ({}) sampled from the retail tables (wxl.light), time {}", params->m_id,
                                   added ? "a retail row" : "the client's row, on a retail map", time);
                }
                return true;
            }
            if (!g_missTold)
            {
                g_missTold = true;
                wxl::Log::Warn("light: LightParams {} is not in the retail tables: {}", params->m_id,
                               added ? "its bands left as they were (the client has none for it)" : "the client's own bands");
            }
            // The client's sampler would read LightIntBand and LightFloatBand rows a retail set never had.
            return added;
        }

        /// The After handler of FindAndAddZoneLight: the retail zone lights over `position` told to the client's near lights.
        void AddRetailZoneLights(const float* position)
        {
            if (!On() || !position)
                return;
            const wxl::Light* service = g_service.Get();
            if (!service || !service->CanZoneLights())
                return;
            const int mapId = MapId();
            ZoneBlend blends[kMaxZoneLights];
            const uint32_t count = ZoneBlends(*service->Table(), mapId, position, blends);
            void* const info = reinterpret_cast<void*>(off::DayNight::g_dnInfo);
            const auto add = reinterpret_cast<off::DayNight::DNInfo::AddZoneLightFn>(off::DayNight::DNInfo::AddZoneLight);
            for (uint32_t i = 0; i < count; ++i)
                add(info, nullptr, static_cast<int32_t>(blends[i].lightId), blends[i].blend);

            static LogGate s_gate;
            const uint64_t now = NowMs();
            if (s_gate.Allow(ActiveKey(blends, count, 0), now))
                wxl::Log::Info("{}", DescribeActive(blends, count, GlobalSet()));
        }
    }

    void Feed::Start(const LightSettings* settings)
    {
        g_settings = settings;
        // The client's tables load in its database initialisation, after the extensions start: its TransformLights is the
        // last thing it does to them, and the retail rows join after it.
        m_ownRows = wxl::Intercept<off::TransformLightsFn, off::TransformLights>().Before([](auto&) { NoteOwnRows(); });
        if (!m_ownRows)
            wxl::Log::Warn("TransformLights: not followed, the retail light rows are not told from the client's own: "
                           "the client's bands stay");
        m_bands = wxl::Intercept<LoadLightingBandsFn, off::DayNight::LoadLightingBands>().Before([](auto& call) {
            if (ServeBands(call.template Arg<0>(), call.template Arg<1>(), call.template Arg<2>()))
                call.Return();
        });
        if (!m_bands)
            wxl::Log::Warn("DayNight::LoadLightingBands: not followed, the client's own bands");
        // The client's zone path (s_useZoneLights) is on in the image.
        m_zones = wxl::Intercept<FindAndAddZoneLightFn, off::DayNight::FindAndAddZoneLight>().After(
            [](auto& call) { AddRetailZoneLights(call.template Arg<0>()); });
        if (!m_zones)
            wxl::Log::Warn("DayNight::FindAndAddZoneLight: not followed, the client's own zone lights");
    }

    bool RetailServed(uint32_t* retailParamsId)
    {
        if (retailParamsId)
            *retailParamsId = g_servedParams;
        return On() && g_servedMs && NowMs() - g_servedMs < 1000;
    }
}
