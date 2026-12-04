// SPDX-License-Identifier: GPL-3.0-or-later
// The world's fog state of each frame (see FogFrame.hpp).

#include "fog/FogFrame.hpp"

#include "fog/FogState.hpp"
#include "fog/FogStyleFile.hpp"
#include "fog/LightHold.hpp"
#include "fog/ViewDistance.hpp"
#include "fog/ViewFog.hpp"
#include "light/CurrentLight.hpp"
#include "light/FogModel.hpp"
#include "light/LightFeed.hpp"
#include "light/ZoneLights.hpp"

#include <wxl/Light.hpp>
#include <wxl/Log.hpp>
#include <wxl/game/Gx.hpp>
#include <wxl/game/GxDevice.hpp>
#include <wxl/offsets/CGGameUI.hpp>
#include <wxl/offsets/CWorldScene.hpp>
#include <wxl/offsets/DayNight.hpp>
#include <wxl/offsets/World.hpp>
#include <wxl/offsets/free/S.hpp>

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

namespace scene::fog
{
    namespace
    {
        namespace off = wxl::offsets;
        namespace dn = wxl::offsets::DayNight::DNInfo::fields;

        /// DNInfo's CurrentLight (m_bands): its place follows from the two offsets the SDK gives for the water members.
        constexpr size_t kBands = dn::m_bands_m_waterColors_0 - offsetof(light::CurrentLight, m_waterColors);
        static_assert(kBands + offsetof(light::CurrentLight, m_waterShallowAlpha) == dn::m_bands_m_waterShallowAlpha);

        /// A fog of the client's (DNFogInfo: colour, start, end, density), as DNInfo holds it three times.
        struct DnFog
        {
            uint32_t color;
            float start, end, density;
        };
        static_assert(sizeof(DnFog) == 0x10);

        const light::CurrentLight& Bands()
        {
            return *reinterpret_cast<const light::CurrentLight*>(off::DayNight::g_dnInfo + kBands);
        }
        const DnFog& FogAt(size_t colorOffset) { return *reinterpret_cast<const DnFog*>(off::DayNight::g_dnInfo + colorOffset); }
        float DnFarClip()
        {
            const float yards = *reinterpret_cast<const float*>(off::DayNight::g_dnInfo + dn::m_farClip);
            return std::isfinite(yards) && yards > 0.0f ? yards : 0.0f;
        }
        float BlendOfInterior() { return *reinterpret_cast<const float*>(off::DayNight::g_dnInfo + dn::m_interiorFogBlend); }

        /// Towards the sun: the direct light's direction (DNInfo::m_light0, the way its light goes) reversed; up when it has
        /// no length.
        void SunDirection(float (&sun)[3])
        {
            const float* d = reinterpret_cast<const float*>(off::DayNight::g_dnInfo + dn::m_light0_m_dir);
            const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (!(len > 1.0e-6f))
                return;
            for (int i = 0; i < 3; ++i)
                sun[i] = -d[i] / len;
        }

        constexpr unsigned kViewXform = 10; ///< the client's GxXform_View

        /// The world's view as the rows of the client's view matrix (row vectors: view = rel.x r0 + rel.y r1 + rel.z r2) and
        /// their inverse; false without a device or when the matrix cannot be inverted.
        bool ViewRows(float (&toView)[3][4], float (&toWorld)[3][4])
        {
            const void* engine = wxl::game::gx::RawGraphicsDevice();
            if (!engine)
                return false;
            const float* m = wxl::game::gxdevice::XformTop(engine, kViewXform);
            const float a[3][3] = {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}};
            const float det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                              a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
            if (!(std::fabs(det) > 1.0e-6f))
                return false;
            const float inv = 1.0f / det;
            const float b[3][3] = {
                {(a[1][1] * a[2][2] - a[1][2] * a[2][1]) * inv, (a[0][2] * a[2][1] - a[0][1] * a[2][2]) * inv,
                 (a[0][1] * a[1][2] - a[0][2] * a[1][1]) * inv},
                {(a[1][2] * a[2][0] - a[1][0] * a[2][2]) * inv, (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * inv,
                 (a[0][2] * a[1][0] - a[0][0] * a[1][2]) * inv},
                {(a[1][0] * a[2][1] - a[1][1] * a[2][0]) * inv, (a[0][1] * a[2][0] - a[0][0] * a[2][1]) * inv,
                 (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * inv},
            };
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 4; ++c)
                {
                    toView[r][c] = c < 3 ? a[r][c] : 0.0f;
                    toWorld[r][c] = c < 3 ? b[r][c] : 0.0f;
                }
            return true;
        }

        int32_t MapId() { return *reinterpret_cast<const int32_t*>(off::s_mapId); }

        /// The liquid type the camera is under, 0 when none (World::SceneCamLiquidStatus, which DayNight::UpdateFog calls with 0
        /// before it takes the liquid's fog).
        int32_t UnderwaterLiquid() { return reinterpret_cast<int32_t(__cdecl*)(float*)>(off::World::SceneCamLiquidStatus)(nullptr); }

        const wxl::Service<wxl::Light> g_light;
        const FogSettings* g_settings = nullptr;
        FogSettings g_applied;
        bool g_applyKnown = false;
        LightHold g_hold;
        WXL_SceneFogState g_state = []
        {
            WXL_SceneFogState state{};
            state.structSize = sizeof state;
            return state;
        }();
        uint32_t g_frames = 0;

        /// Why the retail fog is not the world's, each told once.
        enum Reason : uint32_t
        {
            kNotRetail,
            kNoLight,
            kOverride,
            kViewerFog,
            kNotANumber,
            kReasons
        };
        bool g_told[kReasons] = {};
        bool g_rampTold = false;
        int g_skyState = -1;

        void Tell(Reason reason, const char* why)
        {
            if (g_told[reason])
                return;
            g_told[reason] = true;
            wxl::Log::Info("fog: {}", why);
        }

        bool Near(float a, float b) { return std::fabs(a - b) <= 1.0e-3f * std::max(1.0f, std::fabs(b)); }
        bool SameFog(const DnFog& a, const DnFog& b) { return Near(a.start, b.start) && Near(a.end, b.end) && Near(a.density, b.density); }

        std::string FogText(const DnFog& f)
        {
            char text[96];
            std::snprintf(text, sizeof text, "%.1f..%.1f rate %.2f colour %08X", f.start, f.end, f.density,
                          static_cast<unsigned>(f.color));
            return text;
        }

        /// Whether the client's fog of the camera is the sky's or a map object's: not under a scripted fog nor a liquid, whose
        /// fog stays the client's. The client's fog, whichever it is, is not the retail one here: nothing is taken off the
        /// world, the state only says the retail fog is the one that would be drawn.
        bool SkyFog(const char*& why, Reason& reason)
        {
            if (*reinterpret_cast<const int32_t*>(off::s_fogOverride))
            {
                why = "a scripted fog (DayNight::SetOverrideFog) is on: the client's fog is the world's";
                reason = kOverride;
                return false;
            }
            if (const int32_t liquid = UnderwaterLiquid())
            {
                static char text[96];
                std::snprintf(text, sizeof text, "the camera is under a liquid (type %d): the client's liquid fog is the world's", liquid);
                why = text;
                reason = kViewerFog;
                return false;
            }
            const light::CurrentLight& bands = Bands();
            const float end = std::min(bands.m_fogEnd, DnFarClip());
            const DnFog& fog = FogAt(dn::m_fog_m_color);
            const DnFog& interior = FogAt(dn::m_fogInterior_m_color);
            const bool sky = Near(fog.end, end) && Near(fog.start, end * bands.m_fogStartMul) && Near(fog.density, bands.m_fogRate) &&
                             SameFog(fog, interior);
            // Told when the camera goes from one to the other, with the client's numbers.
            if (g_skyState != (sky ? 1 : 0))
            {
                g_skyState = sky ? 1 : 0;
                wxl::Log::Info("fog: the camera's fog is {}: client fog {} (interior {}, map object's {} blended {:.2f}); the sky's bands "
                               "{:.1f}..{:.1f} rate {:.2f}",
                               sky ? "the sky's" : "a map object's (inside a group with fogs)", FogText(fog), FogText(interior),
                               FogText(FogAt(dn::m_fogGroup_m_color)), BlendOfInterior(), end * bands.m_fogStartMul, end, bands.m_fogRate);
            }
            return true;
        }

        /// The settings followed at the start of a frame: a change is applied and told.
        void Follow()
        {
            const FogSettings& s = *g_settings;
            if (!g_applyKnown || s.RetailViewDistance != g_applied.RetailViewDistance)
                view::Configure(s.RetailViewDistance);
            if (!g_applyKnown || s.RetailFogStyles != g_applied.RetailFogStyles)
                styles::Configure(s.RetailFogStyles);
            if (g_applyKnown && s.RetailFogHoldLight != g_applied.RetailFogHoldLight)
                wxl::Log::Info("fog: RetailFogHoldLight {} (the last light state at the camera held where wxl.light has none)",
                               s.RetailFogHoldLight ? "on" : "off");
            if (g_applyKnown && s.RetailFogLinearHeightCurve != g_applied.RetailFogLinearHeightCurve)
                wxl::Log::Info("fog: RetailFogLinearHeightCurve {} (FogHeightCoefficients all 0 read {})",
                               s.RetailFogLinearHeightCurve ? "on" : "off",
                               s.RetailFogLinearHeightCurve ? "as the line" : "as they are: the height fog whole at every height");
            if (g_applyKnown && (s.RetailViewFog != g_applied.RetailViewFog || s.RetailViewFogStart != g_applied.RetailViewFogStart))
                wxl::Log::Info("fog: the view's end fog {} (from {:.2f} of the far clip)", s.RetailViewFog ? "on" : "off",
                               s.RetailViewFogStart);
            g_applied = s;
            g_applyKnown = true;
        }

        std::string Colour(const WXL_LightRgb& c)
        {
            char text[48];
            std::snprintf(text, sizeof text, "(%.3f, %.3f, %.3f)", c.r, c.g, c.b);
            return text;
        }

        /// The light row the fog is made from, told when its set or its light changes (at most once a second) and every minute
        /// of the game's clock.
        void TellLight(const WXL_LightState& s, const FogResult& fog, uint32_t servedParams, float cameraZ)
        {
            const wxl::Light* service = g_light.Get();
            const float time = service && service->Table()->WorldTimeHalfMinutes ? service->Table()->WorldTimeHalfMinutes() : 0.0f;
            const int halfMinutes = static_cast<int>(time);
            static light::LogGate s_gate;
            const uint64_t key = (uint64_t{s.paramsId} << 32) ^ (uint64_t{s.lightId} << 12) ^ static_cast<uint64_t>(halfMinutes / 2);
            if (!s_gate.Allow(key, GetTickCount64()))
                return;
            const float* h = s.fogHeightCoefficients;
            wxl::Log::Info("fog: LightData of LightParams {} (Light {}) at {:02}:{:02} (wxl.light's state at the camera; the client's "
                           "lighting set is retail {}): FogDensity {:.4g}, FogHeight {:.4g}, FogHeightScaler {:.4g}, FogHeightDensity {:.4g}, "
                           "FogEnd {:.4g} ({}), MainFogStartDist {:.4g}, FogStartOffset {:.4g}, FogZScalar {:.4g}, EndFogColorDistance {:.4g} "
                           "({}), SunFogAngle {:.4g}, SunFogStrength {:.4g} ({}), FogHeightCoefficients [{:.5g}, {:.5g}, {:.5g}, {:.5g}]; "
                           "SkyFogColor {}, EndFogColor {}, FogHeightColor {}, EndFogHeightColor {}, SunFogColor {}; density unit {} a yard "
                           "(guessed)",
                           s.paramsId, s.lightId, halfMinutes / 120, (halfMinutes % 120) / 2, servedParams, s.fogDensity, s.fogHeight,
                           s.fogHeightScaler, s.fogHeightDensity, s.fogEnd, fog.notes.endGiven ? "end ramp on" : "no end ramp",
                           s.mainFogStartDist, s.fogStartOffset, s.fogZScalar, s.endFogColorDistance,
                           fog.notes.endColourGiven ? "colour toward EndFogColor" : "near colours only", s.sunFogAngle, s.sunFogStrength,
                           fog.notes.sunGiven ? "sun fog on" : "no sun fog", h[0], h[1], h[2], h[3], Colour(s.skyFog), Colour(s.endFogColor),
                           Colour(s.fogHeightColor), Colour(s.endFogHeightColor), Colour(s.sunFogColor), light::kDensityUnit);
            wxl::Log::Info("fog: LightParams {}: the height factor shaped by {} (RetailFogLinearHeightCurve {}); the camera {:.0f} yards {} "
                           "FogHeight; {:.0f}% of the scene left at {:.0f} yards along the ground (guessed threshold)",
                           s.paramsId, fog.notes.heightCurveLinear ? "the line (FogHeightCoefficients all 0)" : "FogHeightCoefficients as they are",
                           g_applied.RetailFogLinearHeightCurve ? "on" : "off", std::fabs(cameraZ - s.fogHeight),
                           cameraZ >= s.fogHeight ? "above" : "below", kOpaqueLeft * 100.0f, fog.opaqueDistance);
        }

        /// The light state at the camera: wxl.light's, else the map's last one held (RetailFogHoldLight); then the fog style at
        /// the camera applied to its fog columns; `held` says the state is the one held. False: no light state at the camera.
        bool CameraState(WXL_LightState& state, const float (&camera)[3], bool& held)
        {
            const wxl::Light* service = g_light.Get();
            const bool answered = service && service->Table()->Current && service->Table()->Current(&state) && state.valid;
            const int32_t map = MapId();
            const LightHold::Source source = g_hold.Resolve(answered, map, g_applied.RetailFogHoldLight, state);
            if (source == LightHold::Source::None)
            {
                Tell(kNoLight, "wxl.light has no state at the camera: no retail fog");
                return false;
            }
            held = source == LightHold::Source::Held;
            if (source == LightHold::Source::Held && !g_told[kNoLight])
            {
                g_told[kNoLight] = true;
                wxl::Log::Info("fog: wxl.light has no state at the camera (map {}, camera {:.1f} {:.1f} {:.1f}: outside every Light of a "
                               "map without a global one): the last state held (Light {}, LightParams {}; RetailFogHoldLight)",
                               map, camera[0], camera[1], camera[2], state.lightId, state.paramsId);
            }
            styles::Where where;
            where.map = map;
            where.zone = *reinterpret_cast<const uint32_t*>(off::CGGameUI::m_areaID);
            where.area = *reinterpret_cast<const uint32_t*>(off::CGGameUI::m_subzoneID);
            where.x = camera[0];
            where.y = camera[1];
            styles::Frame(state, where);
            return true;
        }

        /// What the record is made from besides the light: the camera, the far clip, the view's end and the sky's colour.
        FogScene SceneOf(float cameraZ, const ViewFogRamp& ramp)
        {
            FogScene env;
            env.cameraZ = cameraZ;
            env.farClip = DnFarClip();
            env.linearHeightCurve = g_applied.RetailFogLinearHeightCurve;
            env.viewStart = ramp.end > 0.0f ? ramp.start : 0.0f;
            env.viewEnd = ramp.end;
            // Into the client's own fog colour (its sky's horizon: DayNight's sky colour 5, the older client's fog colour).
            const light::Color& sky = Bands().m_skyColors[5];
            env.viewColour[0] = sky.r / 255.0f;
            env.viewColour[1] = sky.g / 255.0f;
            env.viewColour[2] = sky.b / 255.0f;
            SunDirection(env.sunDir);
            return env;
        }

        /// The record of the light state at the camera into `next`, whether or not the retail fog is the world's: under a
        /// scripted fog or a liquid the liquids' fog volumes still read it. False: no light state at the camera.
        bool MakeRecord(WXL_SceneFogState& next, const ViewFogRamp& ramp, WXL_LightState& state, FogResult& fog)
        {
            const float* camera = reinterpret_cast<const float*>(off::CWorldScene::s_camPos);
            const float position[3] = {camera[0], camera[1], camera[2]};
            bool held = false;
            if (!CameraState(state, position, held))
                return false;
            fog = MakeFog(state, SceneOf(position[2], ramp));
            if (!fog.finite)
                return true;
            next.recordValid = 1;
            std::memcpy(next.record, fog.record.f, sizeof next.record);
            next.lightHeld = held ? 1 : 0;
            const WXL_LightRgb* colours[2] = {&state.ambient, &state.direct};
            float* out[2] = {next.ambient, next.direct};
            for (int i = 0; i < 2; ++i)
            {
                out[i][0] = colours[i]->r;
                out[i][1] = colours[i]->g;
                out[i][2] = colours[i]->b;
            }
            return true;
        }

        /// The retail fog of this frame into `next`; false (and told) when it is not the world's.
        bool MakeState(WXL_SceneFogState& next, const ViewFogRamp& ramp)
        {
            WXL_LightState state{};
            FogResult fog;
            const bool lit = MakeRecord(next, ramp, state, fog);
            if (!light::RetailServed())
            {
                Tell(kNotRetail, "the world is not lit by a retail set of the retail tables: the client's fog is the world's");
                return false;
            }
            const char* why = "";
            Reason reason = kViewerFog;
            if (!SkyFog(why, reason))
            {
                Tell(reason, why);
                return false;
            }
            if (!lit)
                return false;
            if (!fog.finite)
            {
                if (!g_told[kNotANumber])
                    wxl::Log::Warn("fog: a record with a value not a number (LightParams {}): no retail fog", state.paramsId);
                g_told[kNotANumber] = true;
                return false;
            }
            uint32_t servedParams = 0;
            light::RetailServed(&servedParams);
            TellLight(state, fog, servedParams, reinterpret_cast<const float*>(off::CWorldScene::s_camPos)[2]);
            next.active = 1;
            next.paramsId = state.paramsId;
            next.opaqueDistance = fog.opaqueDistance;
            next.density = fog.density;
            if (fog.rampRefused && !g_rampTold)
            {
                g_rampTold = true;
                wxl::Log::Warn("fog: the ramp for the client's draws is aberrant: opaque distance {} (density {}), more than {} a yard; "
                               "not handed on",
                               fog.opaqueDistance, fog.density, kRampMaxDensity);
            }
            if (fog.rampValid)
            {
                next.colourValid = 1;
                next.rampValid = 1;
                for (int i = 0; i < 3; ++i)
                    next.colour[i] = fog.colour[i];
                for (int i = 0; i < 4; ++i)
                    next.rampRow[i] = fog.rampRow[i];
            }
            return true;
        }
    }

    void Start(const FogSettings* settings)
    {
        g_settings = settings;
    }

    void WorldFrame()
    {
        if (!g_settings)
            return;
        Follow();
        ++g_frames;
        // The view's end on retail maps, before the state reads the far clip.
        view::Update(light::RetailServed());

        WXL_SceneFogState next{};
        next.structSize = sizeof next;
        next.frame = g_frames;
        next.farClip = DnFarClip();
        next.viewDistance = view::FarClip();
        next.viewCut = view::Cut() ? 1 : 0;
        next.clientFarClip = view::ClientFarClip();
        next.viewValid = ViewRows(next.toView, next.toWorld) ? 1 : 0;
        const ViewFogRamp ramp = ViewFogOf(next.viewDistance, g_applied.RetailViewFog, g_applied.RetailViewFogStart);
        next.viewFogStart = ramp.start;
        next.viewFogEnd = ramp.end;
        if (!MakeState(next, ramp))
        {
            // Not active: the members that need the fog stay 0.
            next.active = 0;
            next.paramsId = 0;
            next.opaqueDistance = 0.0f;
            next.density = 0.0f;
        }
        g_state = next;
    }

    uint32_t CopyState(WXL_SceneFogState* out)
    {
        if (!out)
            return 0;
        const uint32_t size = std::min<uint32_t>(out->structSize ? out->structSize : sizeof g_state, sizeof g_state);
        if (size < sizeof(uint32_t))
            return 0;
        std::memcpy(reinterpret_cast<uint8_t*>(out) + sizeof(uint32_t), reinterpret_cast<const uint8_t*>(&g_state) + sizeof(uint32_t),
                    size - sizeof(uint32_t));
        out->structSize = size;
        return g_state.active;
    }

    const WXL_LightState* CameraLight() { return g_hold.Kept(); }
}
