// SPDX-License-Identifier: GPL-3.0-or-later
// The passes on the whole image in the frame (see PostFrame.hpp).

#include "post/PostFrame.hpp"

#include "fog/FogFrame.hpp"
#include "post/GradePass.hpp"
#include "post/GradePrograms.hpp"
#include "post/NativeAo.hpp"
#include "post/SunShafts.hpp"

#include <wxl/GxNative.hpp>
#include <wxl/Log.hpp>
#include <wxl/offsets/World.hpp>

#include <cstdint>
#include <string>

namespace scene::post
{
    namespace
    {
        namespace off = wxl::offsets;

        const wxl::Service<wxl::GxNative> g_native;
        const PostSettings* g_settings = nullptr;
        /// Between the world pass's start and its end.
        bool g_inWorld = false;

        /// The shadow opacity the ambient occlusion is given before the fog has a light state.
        constexpr float kNoLightShadowOpacity = 0.5f;

        /// The liquid type the camera is under, 0 when none (World::SceneCamLiquidStatus).
        int32_t UnderwaterLiquid() { return reinterpret_cast<int32_t(__cdecl*)(float*)>(off::World::SceneCamLiquidStatus)(nullptr); }
    }

    void Start(const PostSettings* settings)
    {
        g_settings = settings;
        GradePrograms::Get().Compile();
        Follow();
    }

    void Follow()
    {
        if (!g_settings)
            return;
        const PostSettings& s = *g_settings;
        grade::Configure(GradePrograms::Get().Ready(), static_cast<uint32_t>(s.ColorGradingForce));
        ao::Configure(s.RetailAmbientOcclusion, s.RetailAoStrength, s.RetailAoRadius);
        sun::Configure(s.RetailSunShafts, s.RetailSunShaftsStrength);
    }

    void WorldRender() { g_inWorld = true; }

    void LiquidRender(int passType)
    {
        if (passType != 1 || !g_inWorld || UnderwaterLiquid())
            return;
        // A renderer that draws the GX stream itself, version 3 or more (the scene's frame block, compute passes, volumes).
        const wxl::GxNative* gx = g_native.Get();
        if (!gx || !gx->Available() || gx->ApiVersion() < 3)
            return;
        const WXL_GxNativeFrame frame = gx->Frame();
        // The zone's shadow opacity: the fog's light state at the camera (wxl.light's, or the one held).
        const WXL_LightState* light = fog::CameraLight();
        ao::Draw(*gx, frame.width, frame.height, light ? light->shadowOpacity : kNoLightShadowOpacity);
    }

    void WorldRenderEnd(void* device)
    {
        g_inWorld = false;
        sun::Render();
        grade::Render(device);
    }

    void DeviceLost()
    {
        static uint32_t s_calls = 0;
        ++s_calls;
        std::string alive;
        grade::AliveDefault(alive);
        grade::DeviceLost();
        // The first 16 calls, then every power of two.
        if (s_calls <= 16 || (s_calls & (s_calls - 1)) == 0)
            wxl::Log::Info("post effects: device objects released at OnDeviceLost (call {}): {}", s_calls,
                           alive.empty() ? "nothing" : alive);
    }
}
