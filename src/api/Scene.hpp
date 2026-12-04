// SPDX-License-Identifier: GPL-3.0-or-later
// The C++ side of wxl.scene: a small class over the table, and the traits that make Service<Scene> work.
//
//     Service<Scene> scene;
//     void OnLiquidRender(const LiquidRenderArgs&) override
//     {
//         if (scene && scene->Valid()) { /* bind scene->DepthTexture() to a sampler with point filtering */ }
//     }

#pragma once

#include "api/SceneApi.h"

#include <wxl/Service.hpp>

#include <cstddef>
#include <cstring>

class Scene
{
public:
    Scene() = default;
    explicit Scene(const WXL_SceneApi* api) : m_api(api) {}

    /// The state of the current frame; Valid() on the result tells whether the textures can be read.
    WXL_SceneFrame Frame() const
    {
        WXL_SceneFrame frame;
        std::memset(&frame, 0, sizeof frame);
        frame.structSize = sizeof frame;
        m_api->GetFrame(&frame);
        return frame;
    }
    bool Valid() const { return Frame().valid != 0; }

    /// The IDirect3DTexture9* (INTZ) of the world's depth, or null. Not AddRef'd.
    void* DepthTexture() const { return m_api->GetDepthTexture(); }
    /// The IDirect3DTexture9* of the view-space normals (made now if they are not yet), or null. Not AddRef'd.
    void* NormalTexture() const { return m_api->GetNormalTexture(); }
    bool  CaptureNormals() const { return m_api->CaptureNormals() != 0; }

    float LinearizeDepth(float raw) const { return m_api->LinearizeDepth(raw); }
    bool  ViewPosition(float u, float v, float raw, float out[3]) const { return m_api->ViewPosition(u, v, raw, out) != 0; }

private:
    const WXL_SceneApi* m_api = nullptr;
};

template <>
struct wxl::ServiceTraits<Scene>
{
    using Table                           = WXL_SceneApi;
    static constexpr const char* kName    = WXL_SCENE_API_NAME;
    static constexpr uint32_t    kVersion = WXL_SCENE_API_VERSION;
};
