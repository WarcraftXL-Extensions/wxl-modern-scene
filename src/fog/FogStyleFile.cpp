// SPDX-License-Identifier: GPL-3.0-or-later
// The fog styles of the game (see FogStyleFile.hpp).

#include "fog/FogStyleFile.hpp"

#include <wxl/Log.hpp>

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace scene::fog::styles
{
    namespace
    {
        constexpr const char* kFileName = "fog_styles.json";
        /// How often the file's size and time are looked at (GUESS: often enough to tune by hand, cheap: one stat).
        constexpr uint64_t kPollMs = 1000;

        bool g_on = true;
        StyleSet g_set;               // the identity alone until a file is read
        bool g_haveFile = false;
        uint32_t g_generation = 0;
        uint64_t g_lastPoll = 0;
        ULONGLONG g_stamp = 0;        // the file's time
        uint64_t g_size = ~0ull;      // its size; ~0: not seen
        bool g_missingTold = false;

        uint64_t g_key = ~0ull;
        Style g_from, g_shown;
        uint64_t g_fadeStart = 0;
        float g_fadeSeconds = 0.0f;
        std::string g_current = "retail";
        uint64_t g_lastTold = 0;
        uint32_t g_untold = 0;

        std::string FilePath()
        {
            HMODULE module = nullptr;
            char path[MAX_PATH] = {};
            if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    reinterpret_cast<LPCSTR>(&FilePath), &module) ||
                !GetModuleFileNameA(module, path, MAX_PATH))
                return kFileName;
            std::string dir = path;
            const size_t slash = dir.find_last_of("\\/");
            return (slash == std::string::npos ? std::string() : dir.substr(0, slash + 1)) + kFileName;
        }

        std::string Describe(const Style& s)
        {
            if (Identity(s))
                return "the retail fog unchanged";
            char text[400];
            std::snprintf(text, sizeof text,
                          "FogDensity x%.3g, FogHeightDensity x%.3g, FogHeightScaler x%.3g, FogHeight %+.1f yd, MainFogStartDist %+.1f yd, "
                          "SunFogStrength x%.3g, colours toward (%.3f, %.3f, %.3f) by %.2f, height colours toward (%.3f, %.3f, %.3f) by %.2f",
                          s.density, s.heightDensity, s.heightScaler, s.height, s.start, s.sunStrength, s.colour[0], s.colour[1], s.colour[2],
                          s.colourMix, s.heightColour[0], s.heightColour[1], s.heightColour[2], s.heightColourMix);
            return text;
        }

        void Read(const std::string& path)
        {
            std::FILE* file = std::fopen(path.c_str(), "rb");
            if (!file)
            {
                wxl::Log::Warn("fog: styles: {} could not be opened: the styles before kept", path);
                return;
            }
            std::string text;
            char buffer[4096];
            for (size_t n; (n = std::fread(buffer, 1, sizeof buffer, file)) > 0;)
                text.append(buffer, n);
            std::fclose(file);
            StyleSet set;
            std::string error;
            if (!Parse(text, set, error))
            {
                wxl::Log::Warn("fog: styles: {} refused ({}): the styles before kept ({})", path, error,
                               g_haveFile ? "generation " + std::to_string(g_generation) : std::string("the retail fog"));
                return;
            }
            g_set = std::move(set);
            g_haveFile = true;
            ++g_generation;
            uint32_t kinds[4] = {};
            for (const Rule& r : g_set.rules)
                ++kinds[r.kind];
            std::string names;
            for (const std::string& n : g_set.names)
                names += (names.empty() ? "" : ", ") + n;
            wxl::Log::Info("fog: styles: {} read (generation {}): {} style(s) ({}), default \"{}\"; {} rule(s): {} by map, {} by zone, {} by area, "
                           "{} by place; a change of style takes {:.1f} s",
                           path, g_generation, g_set.styles.size(), names, g_set.names[g_set.defaultStyle], g_set.rules.size(), kinds[Rule::Map],
                           kinds[Rule::Zone], kinds[Rule::Area], kinds[Rule::Place], g_set.fadeSeconds);
            for (size_t i = 0; i < g_set.styles.size(); ++i)
                wxl::Log::Info("fog: styles: style \"{}\": {}", g_set.names[i], Describe(g_set.styles[i]));
            for (const std::string& note : g_set.notes)
                wxl::Log::Warn("fog: styles: {}", note);
        }

        void Poll(uint64_t now)
        {
            if (g_lastPoll && now - g_lastPoll < kPollMs)
                return;
            g_lastPoll = now;
            const std::string path = FilePath();
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data))
            {
                if (g_haveFile)
                {
                    g_set = StyleSet{};
                    g_set.names.push_back("retail");
                    g_set.styles.push_back(Style{});
                    g_haveFile = false;
                    ++g_generation;
                    wxl::Log::Info("fog: styles: {} is gone: the retail fog", path);
                }
                if (!g_missingTold)
                {
                    g_missingTold = true;
                    wxl::Log::Info("fog: styles: no style file ({}): the retail fog", path);
                }
                g_size = ~0ull;
                return;
            }
            const uint64_t size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            const ULONGLONG stamp = (static_cast<ULONGLONG>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
            if (size == g_size && stamp == g_stamp)
                return;
            g_size = size;
            g_stamp = stamp;
            g_missingTold = false;
            Read(path);
        }
    }

    void Configure(bool on)
    {
        if (on != g_on)
            wxl::Log::Info("fog: styles: RetailFogStyles {}", on ? "on (the styles of fog_styles.json)" : "off (the retail fog)");
        g_on = on;
        g_key = ~0ull;
    }

    void Frame(WXL_LightState& state, const Where& where)
    {
        if (!g_on)
        {
            g_current = "retail (RetailFogStyles off)";
            return;
        }
        const uint64_t now = GetTickCount64();
        Poll(now);
        if (g_set.styles.empty())
        {
            g_set.names.push_back("retail");
            g_set.styles.push_back(Style{});
        }
        const Choice choice = Choose(g_set, where);
        const uint64_t key = choice.key ^ (static_cast<uint64_t>(g_generation) << 40);
        if (key != g_key)
        {
            const bool first = g_key == ~0ull;
            g_key = key;
            g_from = g_shown;
            g_fadeStart = now;
            g_fadeSeconds = first ? 0.0f : g_set.fadeSeconds;
            // Told at most once a second (the edge of a place's fade can come and go), the ones left out counted.
            if (!g_lastTold || now - g_lastTold >= 1000 || first)
            {
                wxl::Log::Info("fog: styles: at map {} zone {} area {} camera ({:.1f}, {:.1f}): {}{}; {} (faded in over {:.1f} s)", where.map, where.zone,
                               where.area, where.x, where.y, choice.why, g_untold ? " (" + std::to_string(g_untold) + " change(s) not told)" : "",
                               Describe(choice.style), g_fadeSeconds);
                g_lastTold = now;
                g_untold = 0;
            }
            else
                ++g_untold;
            g_current = choice.why;
        }
        const float t = g_fadeSeconds > 0.0f ? std::min(1.0f, static_cast<float>(now - g_fadeStart) / (1000.0f * g_fadeSeconds)) : 1.0f;
        g_shown = t < 1.0f ? Blend(g_from, choice.style, t * t * (3.0f - 2.0f * t)) : choice.style;
        Apply(g_shown, state);
    }

    std::string Current() { return g_current; }
}
