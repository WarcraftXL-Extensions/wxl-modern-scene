// SPDX-License-Identifier: GPL-3.0-or-later
// The map lights of the world's map (see MapLightFrame.hpp).

#include "maplight/MapLightFrame.hpp"

#include "maplight/LightFile.hpp"
#include "maplight/MapLightReport.hpp"
#include "maplight/MapLightSelect.hpp"
#include "maplight/State.hpp"

#include <wxl/Light.hpp>
#include <wxl/Service.hpp>
#include <wxl/game/Io.hpp>
#include <wxl/offsets/CMap.hpp>
#include <wxl/offsets/CWorldScene.hpp>

#include <windows.h>
#include <intrin.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace scene::maplight
{
    namespace
    {
        namespace off = wxl::offsets;

        const wxl::Service<wxl::Light> g_light;
        const MapLightSettings* g_settings = nullptr;
        Options g_applied;
        bool g_configured = false;

        /// The processor's counter against the system's over the minute, for the cost lines: microseconds a tick.
        struct Clock
        {
            uint64_t tsc = 0, qpc = 0;
        } g_clock;
        uint64_t g_minuteSince = 0;

        uint64_t Qpc()
        {
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            return static_cast<uint64_t>(t.QuadPart);
        }

        double Micros(uint64_t qpcTicks)
        {
            LARGE_INTEGER hz;
            QueryPerformanceFrequency(&hz);
            return 1.0e6 * static_cast<double>(qpcTicks) / static_cast<double>(hz.QuadPart);
        }

        bool MapActive() { return *reinterpret_cast<const int32_t*>(off::CMap::bActive) != 0; }
        const char* MapName() { return reinterpret_cast<const char*>(off::CMap::mapName); }

        Vec3 Camera()
        {
            const float* p = reinterpret_cast<const float*>(off::CWorldScene::s_camPos);
            return {p[0], p[1], p[2]};
        }

        /// The world's day progression (0 midnight, 0.5 noon) from wxl.light's clock; noon without it.
        float DayProgression()
        {
            const wxl::Light* light = g_light.Get();
            const WXL_LightApi* api = light ? light->Table() : nullptr;
            if (!api || api->structSize < offsetof(WXL_LightApi, WorldTimeHalfMinutes) + sizeof(void*) || !api->WorldTimeHalfMinutes)
                return 0.5f;
            const float t = api->WorldTimeHalfMinutes();
            if (!std::isfinite(t))
                return 0.5f;
            const float day = std::fmod(t, 2880.0f) / 2880.0f;
            return day < 0.0f ? day + 1.0f : day;
        }

        bool ReadFile(const std::string& name, std::vector<uint8_t>& out)
        {
            void* file = nullptr;
            if (!wxl::game::io::FileOpen(name.c_str(), 0, &file) || !file)
                return false;
            const uint32_t size = wxl::game::io::FileSize(file, nullptr);
            bool ok = size >= 12 && size <= (16u << 20);
            if (ok)
            {
                out.resize(size);
                uint32_t read = 0;
                ok = wxl::game::io::FileRead(file, out.data(), size, &read) && read == size;
            }
            wxl::game::io::FileClose(file);
            return ok;
        }

        Options Wanted()
        {
            Options o;
            o.flicker = g_settings->MapLightFlicker;
            o.probe = g_settings->MapLightProbe;
            o.terrainSkipChoice = g_settings->MapLightTerrainSkipChoice;
            o.cost = g_settings->MapLightCost;
            o.choiceKeep = g_settings->MapLightChoiceKeep;
            o.terrainKeep = g_settings->MapLightTerrainKeep;
            return o;
        }

        void Follow(State& state)
        {
            const Options wanted = Wanted();
            if (g_configured && wanted == g_applied)
                return;
            report::Configured(g_applied, wanted, !g_configured);
            g_applied = wanted;
            g_configured = true;
            state.Configure(wanted);
        }

        /// The map the client loaded: its light file read (the map's directory, as the client names the map's own files).
        void LoadMap(State& state, const char* name)
        {
            report::MapLeft(state);
            const std::string path = std::string(name) + "_lgt.wdt";
            std::vector<uint8_t> bytes;
            File file;
            const bool found = ReadFile("World\\Maps\\" + std::string(name) + "\\" + path, bytes);
            if (found)
                file = Parse(bytes);
            const MapInfo info = state.Load(name, found ? &file : nullptr);
            report::MapMade(info, path.c_str(), file.ok, state.Config().flicker);
        }

        void MinuteLines(State& state, uint64_t now)
        {
            if (!g_minuteSince)
            {
                g_minuteSince = now;
                g_clock = {__rdtsc(), Qpc()};
                return;
            }
            if (now - g_minuteSince < 60000)
                return;
            g_minuteSince = now;
            const uint64_t tsc = __rdtsc(), qpc = Qpc();
            const double perTick = tsc > g_clock.tsc ? Micros(qpc - g_clock.qpc) / static_cast<double>(tsc - g_clock.tsc) : 0.0;
            g_clock = {tsc, qpc};
            report::MinuteLines(state.TakeMinute(), state, perTick);
        }
    }

    void Start(const MapLightSettings* settings)
    {
        g_settings = settings;
    }

    void WorldFrame()
    {
        if (!g_settings)
            return;
        State& state = State::Instance();
        Follow(state);
        ResetMarks();
        if (!MapActive())
        {
            if (state.Loaded())
            {
                report::MapLeft(state);
                state.Unload();
            }
            return;
        }
        const char* name = MapName();
        if (name && name[0] && (!state.Loaded() || state.MapName() != name))
            LoadMap(state, name);
        const bool timed = state.Config().cost;
        const uint64_t start = timed ? __rdtsc() : 0;
        state.Frame(DayProgression(), static_cast<double>(GetTickCount64() % 3600000ull) / 1000.0, Camera());
        if (timed)
            state.CostCounts().colours += __rdtsc() - start;
        MinuteLines(state, GetTickCount64());
    }

    void WorldLeave()
    {
        report::MapLeft(State::Instance());
    }
}
