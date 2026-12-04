// SPDX-License-Identifier: GPL-3.0-or-later
// The scene's per-frame behaviour: what each render event of the client does to the depth and normal targets, and what
// the wxl.scene service answers. One instance, driven by the extension's events.

#pragma once

#include "SceneSettings.hpp"
#include "gpu/SceneGpu.hpp"
#include "scene/Depth.hpp"
#include "scene/Targets.hpp"

#include <wxl/abi/Scene.h>

#include <cstdint>

namespace scene
{
    class Runtime
    {
    public:
        static Runtime& Get();

        void SetSettings(const SceneSettings* settings) { m_settings = settings; }

        /// A device is known: asks it what it can do and writes the startup line (once per device).
        void OnDevice(void* device);

        void WorldRender(void* device);
        void LiquidRender();
        void WorldSceneEnd();
        void WorldRenderEnd(void* device);
        void FrameEnd();
        void DeviceLost(void* params);
        void DeviceReset();

        /// The client is about to release its own device resources (CGxDeviceD3d::IReleaseD3dResources, before its
        /// Reset or the device's destruction): the engine's default-depth pointer is given back and everything of ours
        /// is released now, before the client releases that pointer. Says in the log what was found.
        void ClientReleasing(void* engine, int32_t freeTextures);
        /// The client's release returned.
        void ClientReleased();

        // The service.
        uint32_t           Frame(WXL_SceneFrame* out);
        void*              DepthTexture();
        void*              NormalTexture();
        bool               CaptureNormals();
        float              Linearize(float raw);
        bool               ViewPosition(float u, float v, float raw, float out[3]);

        // For the occlusion: the INTZ texture whatever the stage, whether it is the bound depth buffer, the frame.
        IDirect3DTexture9* RawDepthTexture() const { return m_gpu.DepthTexture(); }
        bool               DepthBound() const { return m_depthBound; }
        uint32_t           FrameNumber() const { return m_frame; }

    private:
        Runtime() : m_targets(m_gpu) {}

        bool Active() const;
        /// A program did not compile: the scene stays FAILED.
        bool ProgramsFailed() const;
        /// Every program is compiled.
        bool ProgramsReady();
        /// The status the service reports: the targets', or FAILED when the programs did not compile.
        Status CurrentStatus() const;
        bool CaptureProjection();
        bool MakeNormals();
        void Configure();
        void NoteStatus(Status status);
        /// Gives the device and the engine's pointer their depth surface back and releases every resource of ours.
        void ReleaseEverything();
        bool Valid() const;

        const SceneSettings* m_settings = nullptr;
        SceneGpu             m_gpu;
        Targets              m_targets;
        Capabilities         m_caps;
        Projection           m_projection;
        Window               m_window;
        Status               m_logged = Status::Off;
        bool                 m_statusLogged = false;
        bool                 m_depthBound = false;  ///< the INTZ surface is the device's depth buffer right now
        bool                 m_hasContent = false;  ///< the texture holds a world (this frame's or the last one's)
        bool                 m_normalsTried = false; ///< this frame's normals were attempted
        bool                 m_normalsMade = false;
        bool                 m_boundLogged = false;
        bool                 m_msaaDropLogged = false;
        uint32_t             m_stage = WXL_SCENE_STAGE_NONE;
        uint32_t             m_frame = 0;
        uint32_t             m_debugLogged = 0;
        uint32_t             m_releases = 0;     ///< the client's releases of its device resources, all told
        uint32_t             m_releaseDepth = 0; ///< how many of them are running now (above 1: entered again)
        uint32_t             m_resetsBegun = 0;  ///< OnDeviceLost: the Reset calls that reached the core's hook
    };
}
