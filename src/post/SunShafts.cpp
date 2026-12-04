// SPDX-License-Identifier: GPL-3.0-or-later
// Native Vulkan volumetric screen-space sun shafts submission (see SunShafts.hpp).

#include "post/SunShafts.hpp"

#include <wxl/GxNative.hpp>
#include <wxl/Log.hpp>

#include <algorithm>
#include <cmath>

namespace scene::post::sun
{
    namespace
    {
        bool g_on = true;
        float g_strength = kDefaultStrength;
        bool g_firstTold = false;
        uint32_t g_lastRefusal = WXL_GX_NATIVE_OK;
    }

    void Configure(bool on, float strength)
    {
        const float clamped = std::isfinite(strength) ? std::clamp(strength, 0.0f, 2.0f) : kDefaultStrength;
        const bool changed = (on != g_on);
        g_on = on;
        g_strength = clamped;
        if (changed)
        {
            wxl::Log::Info("sun shafts (native): {} (strength {:.2f})", g_on ? "on" : "off", g_strength);
        }
    }

    bool Enabled() { return g_on && g_strength > 0.001f; }

    void Render()
    {
        if (!Enabled())
            return;
        static const wxl::Service<wxl::GxNative> native;
        const wxl::GxNative* gx = native.Get();
        if (!gx || !gx->Available() || gx->ApiVersion() < 4u)
            return;
        const WXL_GxNativeFrame nf = gx->Frame();
        if (!nf.inFrame || !nf.width || !nf.height)
            return;

        const Params params = BuildParams(g_strength);
        WXL_GxNativePass pass = wxl::GxNative::Make(kProgram, params.rows, params.Bytes());
        pass.flags = PassFlags(gx->ApiVersion());

        const uint32_t res = gx->Pass(pass);
        if (res != WXL_GX_NATIVE_OK)
        {
            if (res != g_lastRefusal)
            {
                g_lastRefusal = res;
                wxl::Log::Warn("sun shafts (native): {} refused ({}): {}", kProgram, res, gx->LastError());
            }
            return;
        }
        g_lastRefusal = WXL_GX_NATIVE_OK;
        if (!g_firstTold)
        {
            g_firstTold = true;
            wxl::Log::Info("sun shafts (native): active on {}x{} (wxl.gxnative v{}, strength {:.2f}, stencil-masked & skybox-aware); "
                           "GPU times in renderer log (\"by program: wxl-modern-scene/sun_shafts\")",
                           nf.width, nf.height, gx->ApiVersion(), g_strength);
        }
    }
}
