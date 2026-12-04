// SPDX-License-Identifier: GPL-3.0-or-later
// The occlusion's per-frame behaviour and the wxl.scene.occlusion service's answers: the snapshot taken at the end of the
// client's map object groups pass while a consumer tests boxes, handed back by the GPU frames later, the buffer of the
// current camera built from the newest of them, the box tests, the verification and the counters. One instance, driven by
// the scene's events and by the service.

#pragma once

#include "SceneSettings.hpp"
#include "gpu/OcclusionGpu.hpp"
#include "occlusion/Capture.hpp"
#include "occlusion/Occlusion.hpp"
#include "occlusion/Verify.hpp"

#include <wxl/abi/SceneOcclusion.h>

#include <cstdint>
#include <vector>

namespace scene
{
    class Runtime;

    class OcclusionRuntime
    {
    public:
        static OcclusionRuntime& Get();

        void SetSettings(const SceneSettings* settings) { m_settings = settings; }

        // The scene's events.
        void WorldRender(void* device);
        void WorldRenderEnd();
        void DeviceLost();
        /// The client is about to release its device resources (CGxDeviceD3d::IReleaseD3dResources, before its Reset
        /// or the device's destruction): everything of the occlusion is released now on the device that made it, or
        /// forgotten without a call when the client's device is another (the old one destroyed); `goes`: the device is
        /// destroyed after, forget it. Returns what was alive before, for the log.
        std::string ClientReleasing(void* clientDevice, bool goes);
        void WorldChanged();
        /// The client's map object groups pass returned (CWorldScene::RenderMapObjDefGroups): the depth holds the terrain
        /// and the map objects and nothing else. Takes the snapshot when a consumer tests boxes.
        void MapObjectsDrawn();

        // The service.
        uint32_t BeginFrame(const float view[16], const float projection[16]);
        uint32_t TestBox(const float boxMin[3], const float boxMax[3], uint32_t channel, uint32_t key);
        void     Exclude(const float* boxes, uint32_t count);
        uint32_t TakeMissed(uint32_t channel, uint32_t* keys, uint32_t capacity);
        uint32_t Stats(WXL_OcclusionStats* out, uint32_t reserved);
        void     DebugBox(const float boxMin[3], const float boxMax[3], uint32_t argb);
        void     GpuTimerBegin(uint32_t slot);
        void     GpuTimerEnd(uint32_t slot);

    private:
        OcclusionRuntime() = default;
        bool Enabled() const;
        bool Usable();
        void PollReadbacks();
        /// Orders the copy of the depth for the camera given, and the verification queries; false when nothing was taken.
        bool TakeSnapshot(const float view[16], const float projection[16], std::vector<float>& exclude);

        /// What is known of a snapshot while the GPU copies it.
        struct Pending
        {
            int                slot = -1;
            uint32_t           frame = 0;
            occlusion::Camera  camera;
            uint32_t           pixelsX = 0, pixelsY = 0, width = 0, height = 0;
            std::vector<float> exclude;
        };

        const SceneSettings*  m_settings = nullptr;
        OcclusionGpu          m_gpu;
        occlusion::Snapshot   m_snapshot;   ///< the newest one handed back
        occlusion::Buffer     m_buffer;
        occlusion::Verifier   m_verifier;
        occlusion::CapturePlan m_plan;
        std::vector<Pending>  m_pending;
        std::vector<OcclusionGpu::DebugBox> m_debug;
        occlusion::Camera     m_camera;     ///< this frame's, from BeginFrame
        float                 m_cameraKey[32] = {};
        uint32_t              m_frame = 0;  ///< the world pass (the scene's counter)
        uint32_t              m_builtFrame = 0xFFFFFFFFu;
        uint32_t              m_status = WXL_OCCLUSION_STATUS_WAITING;
        bool                  m_supportedKnown = false, m_supported = false;
        uint32_t              m_snapshotsTaken = 0, m_snapshotsDropped = 0;
        float                 m_buildMicroseconds = 0.0f, m_captureMicroseconds = 0.0f, m_readbackMicroseconds = 0.0f;
        WXL_OcclusionChannelStats m_frameChannels[WXL_OCCLUSION_CHANNELS] = {};
        double                m_gpuMilliseconds[OcclusionGpu::kTimers] = {};
        uint32_t              m_gpuReadings[OcclusionGpu::kTimers] = {};
        uint32_t              m_loggedUnsupported = 0;
    };
}
