// SPDX-License-Identifier: GPL-3.0-or-later

#include "OcclusionRuntime.hpp"

#include "Runtime.hpp"

#include <wxl/Log.hpp>
#include <wxl/game/Gx.hpp>
#include <wxl/game/GxDevice.hpp>
#include <wxl/offsets/CWorldScene.hpp>

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

namespace scene
{
    namespace
    {
        uint64_t Ticks()
        {
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            return static_cast<uint64_t>(t.QuadPart);
        }

        float Microseconds(uint64_t ticks)
        {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            return f.QuadPart ? static_cast<float>(static_cast<double>(ticks) * 1e6 / static_cast<double>(f.QuadPart)) : 0.0f;
        }

        constexpr uint32_t kTooOld = 1000;    ///< frames subtracted from a snapshot that must not be used any more
        constexpr uint32_t kViewXform = 10;   ///< the client's GxXform_View
    }

    OcclusionRuntime& OcclusionRuntime::Get()
    {
        static OcclusionRuntime* instance = new OcclusionRuntime; // never destroyed: the device is gone before the statics are
        return *instance;
    }

    bool OcclusionRuntime::Enabled() const
    {
        return m_settings && m_settings->Enabled && m_settings->Occlusion;
    }

    bool OcclusionRuntime::Usable()
    {
        if (!Enabled())
        {
            m_status = WXL_OCCLUSION_STATUS_OFF;
            return false;
        }
        if (!m_supported)
        {
            m_status = WXL_OCCLUSION_STATUS_UNSUPPORTED;
            return false;
        }
        if (!Runtime::Get().DepthBound() || !Runtime::Get().RawDepthTexture())
        {
            m_status = WXL_OCCLUSION_STATUS_NO_SCENE;
            return false;
        }
        return true;
    }

    void OcclusionRuntime::WorldRender(void* device)
    {
        m_frame = Runtime::Get().FrameNumber();
        m_plan.NewFrame(m_frame);
        m_verifier.NewFrame();
        auto* d3d = static_cast<IDirect3DDevice9*>(device);
        if (d3d && (!m_supportedKnown || m_gpu.Device() != d3d))
        {
            const char* why = nullptr;
            m_supported      = m_gpu.Probe(d3d, why);
            m_supportedKnown = true;
            if (m_supported)
                wxl::Log::Info("occlusion: service wxl.scene.occlusion v{} ready (blocks of {} pixels, {} snapshots in flight, "
                               "{} queries; GPU timestamps {})", WXL_SCENE_OCCLUSION_API_VERSION, OcclusionGpu::kBlock,
                               OcclusionGpu::kSlots, OcclusionGpu::kQueries, m_gpu.Timestamps() ? "available" : "unavailable");
            else if (m_loggedUnsupported++ == 0)
                wxl::Log::Warn("occlusion: unavailable on this device ({}): every box is drawn", why ? why : "?");
        }
        if (!m_supported) return;
        PollReadbacks();
        m_verifier.Poll(m_gpu, m_frame);
        m_gpu.PollTimers(m_gpuMilliseconds, m_gpuReadings);
    }

    void OcclusionRuntime::PollReadbacks()
    {
        // The oldest first: a newer one done replaces it.
        for (auto it = m_pending.begin(); it != m_pending.end();)
        {
            if (!m_gpu.Done(it->slot))
            {
                ++it;
                continue;
            }
            const uint64_t t0 = Ticks();
            if (m_gpu.Read(it->slot, m_snapshot.nearZ, m_snapshot.farZ))
            {
                m_snapshot.width   = it->width;
                m_snapshot.height  = it->height;
                m_snapshot.pixelsX = it->pixelsX;
                m_snapshot.pixelsY = it->pixelsY;
                m_snapshot.block   = OcclusionGpu::kBlock;
                m_snapshot.pixelCentre = 0.0f; // Direct3D 9: a pixel's sample at its whole screen position
                m_snapshot.camera  = it->camera;
                m_snapshot.frame   = it->frame;
                m_snapshot.valid   = true;
                for (size_t k = 0; k + 6 <= it->exclude.size(); k += 6)
                    occlusion::Exclude(m_snapshot, &it->exclude[k], &it->exclude[k + 3]);
                m_readbackMicroseconds = Microseconds(Ticks() - t0);
                it = m_pending.erase(it);
                continue;
            }
            if (m_gpu.Done(it->slot))
            {
                ++it; // still drawing (DONOTWAIT): next frame
                continue;
            }
            ++m_snapshotsDropped;
            it = m_pending.erase(it);
        }
    }

    uint32_t OcclusionRuntime::BeginFrame(const float view[16], const float projection[16])
    {
        if (!Usable() || !view || !projection) return 0;
        float key[32];
        std::memcpy(key, view, sizeof(float) * 16);
        std::memcpy(key + 16, projection, sizeof(float) * 16);
        if (m_builtFrame == m_frame && std::memcmp(key, m_cameraKey, sizeof key) == 0) return m_buffer.Valid() ? 1u : 0u;
        std::memcpy(m_cameraKey, key, sizeof key);
        m_builtFrame = m_frame;
        if (!occlusion::MakeCamera(view, projection, m_camera))
        {
            m_buffer.Clear();
            m_status = WXL_OCCLUSION_STATUS_NO_CAMERA;
            return 0;
        }
        PollReadbacks();
        const uint64_t t0 = Ticks();
        const bool     ok = m_buffer.Build(m_snapshot, m_camera, m_frame);
        m_buildMicroseconds = Microseconds(Ticks() - t0);
        m_status = ok ? WXL_OCCLUSION_STATUS_READY : (m_snapshot.valid ? WXL_OCCLUSION_STATUS_STALE : WXL_OCCLUSION_STATUS_WAITING);
        return ok ? 1u : 0u;
    }

    uint32_t OcclusionRuntime::TestBox(const float boxMin[3], const float boxMax[3], uint32_t channel, uint32_t key)
    {
        if (channel >= WXL_OCCLUSION_CHANNELS || !boxMin || !boxMax) return 0;
        WXL_OcclusionChannelStats& stats = m_verifier.Channel(channel);
        ++stats.tested;
        m_plan.NoteTest();
        if (m_builtFrame != m_frame || !m_buffer.Valid() || !Enabled()) return 0;
        if (m_buffer.TestBox(boxMin, boxMax) != occlusion::Buffer::Result::Hidden) return 0;
        ++stats.hidden;
        if (key && m_settings->OcclusionVerify > 0) m_verifier.Candidate(channel, key, boxMin, boxMax);
        return 1;
    }

    void OcclusionRuntime::Exclude(const float* boxes, uint32_t count)
    {
        if (!Enabled() || !Runtime::Get().DepthBound()) return;
        m_plan.Exclude(boxes, count);
    }

    void OcclusionRuntime::MapObjectsDrawn()
    {
        if (!m_plan.Due() || !Usable()) return;
        // The camera the client drew this pass with: the top of its view transform and its camera position, and the
        // projection it hands to Direct3D.
        const void* engine = wxl::game::gx::RawGraphicsDevice();
        if (!engine) return;
        float view[16], projection[16];
        occlusion::WorldToView(wxl::game::gxdevice::XformTop(engine, kViewXform),
                               reinterpret_cast<const float*>(wxl::offsets::CWorldScene::s_camPos), view);
        const float* api = wxl::game::gxdevice::ApiProjection(engine);
        std::copy(api, api + 16, projection);
        std::vector<float> exclude;
        if (!m_plan.Take(exclude))
        {
            ++m_snapshotsDropped; // too many boxes named: one that is not named would occlude
            return;
        }
        TakeSnapshot(view, projection, exclude);
    }

    bool OcclusionRuntime::TakeSnapshot(const float view[16], const float projection[16], std::vector<float>& exclude)
    {
        const uint64_t t0 = Ticks();
        occlusion::Camera camera;
        if (!occlusion::MakeCamera(view, projection, camera)) return false;
        auto* device = m_gpu.Device();
        D3DVIEWPORT9 viewport{};
        if (!device || FAILED(device->GetViewport(&viewport)) || !viewport.Width || !viewport.Height) return false;
        Projection p;
        if (!ProjectionFromMatrix(projection, viewport.MinZ, viewport.MaxZ, p)) return false;

        // This frame's hidden boxes, against the depth that now holds this frame's occluders.
        const uint32_t budget = static_cast<uint32_t>(std::max(0, m_settings->OcclusionVerify));
        if (budget && m_verifier.Candidates() && m_gpu.OpenQueries(camera.worldToClip, camera.eye))
        {
            m_verifier.Issue(m_gpu, budget, m_frame);
            m_gpu.CloseQueries();
        }

        uint32_t width = 0, height = 0;
        const int slot = m_gpu.Snapshot(Runtime::Get().RawDepthTexture(), viewport.X, viewport.Y, viewport.Width, viewport.Height, p,
                                        width, height);
        if (slot < 0)
        {
            ++m_snapshotsDropped;
            m_captureMicroseconds = Microseconds(Ticks() - t0);
            return false;
        }
        Pending pending;
        pending.slot    = slot;
        pending.frame   = m_frame;
        pending.camera  = camera;
        pending.pixelsX = viewport.Width;
        pending.pixelsY = viewport.Height;
        pending.width   = width;
        pending.height  = height;
        pending.exclude = std::move(exclude);
        m_pending.push_back(std::move(pending));
        ++m_snapshotsTaken;
        m_captureMicroseconds = Microseconds(Ticks() - t0);
        return true;
    }

    uint32_t OcclusionRuntime::TakeMissed(uint32_t channel, uint32_t* keys, uint32_t capacity)
    {
        return m_verifier.Take(channel, keys, capacity);
    }

    uint32_t OcclusionRuntime::Stats(WXL_OcclusionStats* out, uint32_t)
    {
        if (!out || out->structSize < sizeof(uint32_t) * 2) return 0;
        WXL_OcclusionStats s;
        std::memset(&s, 0, sizeof s);
        s.structSize           = sizeof s;
        s.status               = m_status;
        s.frame                = m_frame;
        s.snapshotAge          = m_snapshot.valid ? m_frame - m_snapshot.frame : 0;
        s.width                = m_buffer.Width();
        s.height               = m_buffer.Height();
        s.occludingTexels      = m_buffer.Valid() ? m_buffer.Occluding() : 0;
        s.pendingReadbacks     = static_cast<uint32_t>(m_pending.size());
        s.pendingQueries       = m_verifier.InFlight();
        s.snapshotsTaken       = m_snapshotsTaken;
        s.snapshotsDropped     = m_snapshotsDropped;
        s.buildMicroseconds    = m_buildMicroseconds;
        s.captureMicroseconds  = m_captureMicroseconds;
        s.readbackMicroseconds = m_readbackMicroseconds;
        for (uint32_t c = 0; c < WXL_OCCLUSION_CHANNELS; ++c) s.channels[c] = m_verifier.Channel(c);
        for (uint32_t k = 0; k < OcclusionGpu::kTimers; ++k)
        {
            s.gpuMilliseconds[k] = static_cast<float>(m_gpuMilliseconds[k]);
            s.gpuReadings[k]     = m_gpuReadings[k];
        }
        const uint32_t size = std::min<uint32_t>(out->structSize, sizeof s);
        std::memcpy(out, &s, size);
        out->structSize = size;
        return 1;
    }

    void OcclusionRuntime::DebugBox(const float boxMin[3], const float boxMax[3], uint32_t argb)
    {
        if (!Enabled() || !boxMin || !boxMax || m_debug.size() >= 4096) return;
        OcclusionGpu::DebugBox b{ { boxMin[0], boxMin[1], boxMin[2] }, { boxMax[0], boxMax[1], boxMax[2] }, argb };
        m_debug.push_back(b);
    }

    void OcclusionRuntime::GpuTimerBegin(uint32_t slot)
    {
        if (m_supported && Runtime::Get().DepthBound()) m_gpu.TimerBegin(slot);
    }

    void OcclusionRuntime::GpuTimerEnd(uint32_t slot)
    {
        if (m_supported) m_gpu.TimerEnd(slot);
    }

    void OcclusionRuntime::WorldRenderEnd()
    {
        if (!m_debug.empty() && m_supported && m_camera.valid && m_builtFrame == m_frame)
            m_gpu.DrawBoxes(m_debug, m_camera.worldToClip, m_camera.eye);
        m_debug.clear();
    }

    std::string OcclusionRuntime::ClientReleasing(void* clientDevice, bool goes)
    {
        const std::string alive = m_gpu.Alive();
        if (m_gpu.Device() && m_gpu.Device() != clientDevice) m_gpu.AbandonDevice();
        DeviceLost();
        if (goes)
        {
            m_gpu.ForgetDevice();
            m_supportedKnown = false;
        }
        return alive;
    }

    void OcclusionRuntime::DeviceLost()
    {
        m_gpu.ReleaseAll();
        m_pending.clear();
        m_snapshot.valid = false;
        m_buffer.Clear();
        m_verifier.Lost();
        m_debug.clear();
        m_plan.Reset();
    }

    void OcclusionRuntime::WorldChanged()
    {
        // A new map or a teleport through a loading screen: nothing taken before may occlude.
        m_snapshot.valid = false;
        for (Pending& p : m_pending) p.frame = m_frame - kTooOld;
        m_buffer.Clear();
    }
}
