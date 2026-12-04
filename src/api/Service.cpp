// SPDX-License-Identifier: GPL-3.0-or-later

#include "api/Service.hpp"

#include "OcclusionRuntime.hpp"
#include "Runtime.hpp"
#include "fog/FogFrame.hpp"
#include "maplight/Table.hpp"
#include "scene/Horizon.hpp"

#include <wxl/MapLight.hpp>
#include <wxl/Scene.hpp>
#include <wxl/SceneFog.hpp>
#include <wxl/SceneOcclusion.hpp>
#include <wxl/Service.hpp>

namespace scene::service
{
    namespace
    {
        uint32_t __cdecl GetFrame(WXL_SceneFrame* out) { return Runtime::Get().Frame(out); }
        void*    __cdecl GetDepthTexture() { return Runtime::Get().DepthTexture(); }
        void*    __cdecl GetNormalTexture() { return Runtime::Get().NormalTexture(); }
        uint32_t __cdecl CaptureNormals() { return Runtime::Get().CaptureNormals() ? 1u : 0u; }
        float    __cdecl LinearizeDepth(float raw) { return Runtime::Get().Linearize(raw); }
        uint32_t __cdecl ViewPosition(float u, float v, float raw, float out[3])
        {
            return Runtime::Get().ViewPosition(u, v, raw, out) ? 1u : 0u;
        }

        const WXL_SceneApi g_table = { sizeof(WXL_SceneApi), WXL_SCENE_API_VERSION, &GetFrame,       &GetDepthTexture,
                                       &GetNormalTexture,    &CaptureNormals,       &LinearizeDepth, &ViewPosition,
                                       &horizon::SetBudget,  &horizon::Budget };
    }

    namespace
    {
        OcclusionRuntime& Occ() { return OcclusionRuntime::Get(); }
        uint32_t __cdecl BeginFrame(const float view[16], const float projection[16]) { return Occ().BeginFrame(view, projection); }
        uint32_t __cdecl TestBox(const float mn[3], const float mx[3], uint32_t channel, uint32_t key) { return Occ().TestBox(mn, mx, channel, key); }
        void     __cdecl Exclude(const float* boxes, uint32_t count) { Occ().Exclude(boxes, count); }
        uint32_t __cdecl TakeMissed(uint32_t channel, uint32_t* keys, uint32_t capacity) { return Occ().TakeMissed(channel, keys, capacity); }
        uint32_t __cdecl GetStats(WXL_OcclusionStats* out, uint32_t reserved) { return Occ().Stats(out, reserved); }
        void     __cdecl DebugBox(const float mn[3], const float mx[3], uint32_t argb) { Occ().DebugBox(mn, mx, argb); }
        void     __cdecl GpuTimerBegin(uint32_t slot) { Occ().GpuTimerBegin(slot); }
        void     __cdecl GpuTimerEnd(uint32_t slot) { Occ().GpuTimerEnd(slot); }

        const WXL_SceneOcclusionApi g_occlusion = { sizeof(WXL_SceneOcclusionApi), WXL_SCENE_OCCLUSION_API_VERSION, &BeginFrame, &TestBox,
                                                    &Exclude, &TakeMissed, &GetStats, &DebugBox, &GpuTimerBegin, &GpuTimerEnd };
    }

    namespace
    {
        uint32_t __cdecl GetFogState(WXL_SceneFogState* out) { return fog::CopyState(out); }

        const WXL_SceneFogApi g_fog = { sizeof(WXL_SceneFogApi), WXL_SCENE_FOG_API_VERSION, &GetFogState };
    }

    const WXL_SceneApi& Table() { return g_table; }

    bool Publish() { return wxl::Publish<wxl::Scene>(&g_table); }

    bool PublishOcclusion() { return wxl::Publish<wxl::SceneOcclusion>(&g_occlusion); }

    bool PublishFog() { return wxl::Publish<wxl::SceneFog>(&g_fog); }

    bool PublishMapLight() { return wxl::Publish<wxl::MapLight>(&maplight::Table()); }
}
