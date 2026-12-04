// SPDX-License-Identifier: GPL-3.0-or-later

#include "Runtime.hpp"

#include "OcclusionRuntime.hpp"

#include <wxl/Log.hpp>
#include <wxl/game/Gx.hpp>
#include <wxl/game/GxDevice.hpp>
#include <wxl/offsets/CGxDevice.hpp>
#include <wxl/offsets/CGxDeviceD3d.hpp>

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace scene
{
    namespace
    {
        namespace off = wxl::offsets;

        /// The engine's device record, or null before graphics is up.
        void* Engine() { return wxl::game::gx::RawGraphicsDevice(); }

        /// The engine's own pointer to the default depth surface (CGxDeviceD3d::m_defDepthSurface). Whether the class is
        /// the one this offset belongs to is checked when the surface is swapped: the slot must hold the surface the
        /// device reports as bound.
        void** DepthSlot()
        {
            void* engine = Engine();
            if (!engine) return nullptr;
            return &wxl::game::gxdevice::Field<void*>(engine, off::CGxDeviceD3d::fields::m_defDepthSurface);
        }

        int MultisampleCount(uint32_t type)
        {
            return type <= 1 ? 1 : static_cast<int>(type);
        }

        /// The first eight times, then every power of two: a loop shows in the log without filling it.
        bool Worth(uint32_t count)
        {
            return count <= 8 || (count & (count - 1)) == 0;
        }

        // CGxDeviceD3d::ISceneBegin, which tests the device and resets it at the start of a frame after a lost one.
        constexpr uintptr_t kSceneBegin = 0x006A3350, kSceneBeginEnd = 0x006A3417;

        /// The client's return addresses on this thread's stack, innermost first: the values on the stack that point
        /// into Wow.exe's code just past a call instruction. A heuristic (a stale value can pass), for the log only.
        /// `sceneBegins` counts those inside ISceneBegin: more than one means it was entered again from below itself.
        std::string ClientCallers(uint32_t& sceneBegins)
        {
            sceneBegins = 0;
            const auto  base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            const auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto* nt   = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
            const uintptr_t codeBegin = base + nt->OptionalHeader.BaseOfCode;
            const uintptr_t codeEnd   = codeBegin + nt->OptionalHeader.SizeOfCode;
            const auto*     tib       = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
            const uintptr_t here      = reinterpret_cast<uintptr_t>(&tib) & ~static_cast<uintptr_t>(3);
            const uintptr_t top       = std::min<uintptr_t>(reinterpret_cast<uintptr_t>(tib->StackBase), here + 512 * 1024);

            std::string out;
            int         listed = 0;
            for (uintptr_t at = here; at + sizeof(uintptr_t) <= top; at += sizeof(uintptr_t))
            {
                const uintptr_t value = *reinterpret_cast<const uintptr_t*>(at);
                if (value < codeBegin + 6 || value >= codeEnd) continue;
                const auto* code = reinterpret_cast<const uint8_t*>(value);
                const auto  indirect = [](uint8_t op, uint8_t modrm) { return op == 0xFF && ((modrm >> 3) & 7) == 2; };
                const bool  call = code[-5] == 0xE8 || indirect(code[-6], code[-5]) || indirect(code[-3], code[-2]) ||
                                  indirect(code[-2], code[-1]);
                if (!call) continue;
                if (value > kSceneBegin && value <= kSceneBeginEnd) ++sceneBegins;
                if (listed < 32)
                {
                    char text[12];
                    std::snprintf(text, sizeof text, "%s%08X", listed ? " " : "", static_cast<unsigned>(value));
                    out += text;
                    ++listed;
                }
            }
            return out.empty() ? std::string("none found") : out;
        }

        std::string Hex(uint32_t value)
        {
            char text[12];
            std::snprintf(text, sizeof text, "0x%08X", static_cast<unsigned>(value));
            return text;
        }
    }

    Runtime& Runtime::Get()
    {
        static Runtime* instance = new Runtime; // never destroyed: the device is gone before the statics are
        return *instance;
    }

    bool Runtime::Active() const
    {
        return m_settings && m_settings->Enabled;
    }

    void Runtime::Configure()
    {
        Config config;
        config.enabled       = m_settings && m_settings->Enabled;
        config.normals       = m_settings && m_settings->Normals;
        config.normalDivisor = m_settings ? static_cast<uint32_t>(std::max(1, m_settings->NormalDivisor)) : 1u;
        config.multisampled  = m_settings && m_settings->TryMultisampled;
        m_targets.Configure(config);
    }

    void Runtime::NoteStatus(Status status)
    {
        if (m_statusLogged && status == m_logged) return;
        m_statusLogged = true;
        m_logged       = status;
        switch (status)
        {
            case Status::Ready:
                wxl::Log::Info("scene: depth ready, INTZ {}x{}{}{}", m_targets.Width(), m_targets.Height(),
                               m_targets.NormalWidth() ? " with normals" : ", no normals",
                               m_caps.samples > 1 ? " (next to a multisampled back buffer, TryMultisampled: undefined by D3D9)" : "");
                break;
            case Status::Multisampled:
                wxl::Log::Warn("scene: unavailable, the client draws with {}x multisampling (gxMultisample): a readable depth "
                               "cannot match it. Set gxMultisample to 1, or turn DropMultisampling (at the next reset) or TryMultisampled (undefined by D3D9) on",
                               MultisampleCount(m_caps.samples));
                break;
            case Status::NoIntz:
                wxl::Log::Warn("scene: unavailable, the device has no INTZ depth texture ({})", m_caps.detail);
                break;
            case Status::Failed:
                wxl::Log::Warn("scene: unavailable, the depth target could not be created");
                break;
            default:
                break;
        }
    }

    void Runtime::OnDevice(void* rawDevice)
    {
        auto* device = static_cast<IDirect3DDevice9*>(rawDevice);
        if (!device) return;
        if (m_gpu.Probed() && m_gpu.Device() == device) return;
        if (!m_gpu.Probe(device, m_caps)) return;
        // A new device (the client destroyed its own and made another, which goes through no Reset): nothing of the
        // old one is lost any more.
        m_targets.DeviceReset();
        m_targets.SetIntzSupported(m_caps.intz);
        if (m_caps.intz && m_caps.samples <= 1)
        {
            wxl::Log::Info("scene: depth via INTZ on {} ({}x{} backbuffer), normals {}{}", m_caps.adapter, m_caps.width,
                           m_caps.height, m_caps.normalsHalf ? "in 16-bit float" : "in 8 bits",
                           m_settings && m_settings->Enabled ? "" : "; switched off by the Enabled setting");
        }
        else if (m_caps.intz)
        {
            wxl::Log::Warn("scene: depth via INTZ is supported by {} but the client draws with {}x multisampling "
                           "(gxMultisample): no readable depth until it is 1 (DropMultisampling takes effect at the next reset; "
                           "TryMultisampled goes ahead anyway, undefined by D3D9)",
                           m_caps.adapter, MultisampleCount(m_caps.samples));
        }
        else
        {
            wxl::Log::Warn("scene: no INTZ on {} ({}): no scene depth, and no fallback (a depth-only pass would need the "
                           "client's draw calls)", m_caps.adapter, m_caps.detail);
        }
    }

    void Runtime::WorldRender(void* rawDevice)
    {
        OnDevice(rawDevice);
        Configure();
        m_depthBound = false;
        if (!m_gpu.Probed()) return;
        if (!Active())
        {
            m_gpu.UnbindDepth();
            m_hasContent = false;
            return;
        }

        uint32_t width = 0, height = 0, samples = 0;
        m_gpu.ColorTarget(width, height, samples);
        const uint32_t generation = m_targets.Generation();
        const bool     usable     = m_targets.BeginFrame(width, height, samples);
        NoteStatus(m_targets.GetStatus());
        if (generation != m_targets.Generation()) m_hasContent = false;
        if (!usable)
        {
            m_hasContent = false;
            return;
        }

        if (!m_gpu.BindDepth(DepthSlot()))
        {
            m_hasContent = false;
            return;
        }
        if (!m_boundLogged)
        {
            m_boundLogged = true;
            wxl::Log::Info("scene: the world draws into the INTZ surface ({}); the engine's default-depth pointer {}",
                           m_gpu.DepthBound() ? "bound" : "not bound",
                           m_gpu.SlotPatched() ? "follows it (offset confirmed)" : "was not found at the expected offset, left alone");
        }
        m_depthBound   = true;
        m_hasContent   = true;
        m_normalsTried = false;
        m_normalsMade  = false;
        m_stage        = WXL_SCENE_STAGE_STARTED;
        ++m_frame;
    }

    bool Runtime::CaptureProjection()
    {
        void* engine = Engine();
        if (!engine) return false;
        const float* matrix = wxl::game::gxdevice::ApiProjection(engine);
        const float  zMin   = wxl::game::gxdevice::Field<float>(engine, off::CGxDevice::fields::m_viewport_m_z_m_l);
        const float  zMax   = wxl::game::gxdevice::Field<float>(engine, off::CGxDevice::fields::m_viewport_m_z_m_h);
        Projection   projection;
        if (!ProjectionFromMatrix(matrix, zMin, zMax, projection)) return false;
        m_projection = projection;

        // The viewport is kept by the engine as fractions of the window, y up; the texture is y down.
        const float x0 = wxl::game::gxdevice::Field<float>(engine, off::CGxDevice::fields::m_viewport_m_x_m_l);
        const float x1 = wxl::game::gxdevice::Field<float>(engine, off::CGxDevice::fields::m_viewport_m_x_m_h);
        const float y0 = wxl::game::gxdevice::Field<float>(engine, off::CGxDevice::fields::m_viewport_m_y_m_l);
        const float y1 = wxl::game::gxdevice::Field<float>(engine, off::CGxDevice::fields::m_viewport_m_y_m_h);
        Window      window{ x0, 1.0f - y1, x1, 1.0f - y0 };
        if (window.u1 > window.u0 && window.v1 > window.v0 && window.u0 >= -0.01f && window.v0 >= -0.01f && window.u1 <= 1.01f && window.v1 <= 1.01f)
            m_window = window;
        else
            m_window = Window{};
        return true;
    }

    bool Runtime::MakeNormals()
    {
        if (!m_depthBound && !m_hasContent) return false;
        if (!Active() || !m_settings->Normals || !m_targets.Ready() || !m_targets.NormalWidth()) return false;
        if (m_normalsTried) return m_normalsMade;
        m_normalsTried = true;
        if (!m_projection.valid && !CaptureProjection()) return false;
        m_normalsMade = m_gpu.DrawNormals(m_projection, m_window);
        return m_normalsMade;
    }

    void Runtime::LiquidRender()
    {
        if (!m_depthBound || m_stage != WXL_SCENE_STAGE_STARTED) return; // the first liquid pass of the frame only
        m_stage = WXL_SCENE_STAGE_OPAQUE;
        CaptureProjection();
        MakeNormals();
    }

    void Runtime::WorldSceneEnd()
    {
        if (!m_depthBound) return;
        m_stage = WXL_SCENE_STAGE_COMPLETE;
        CaptureProjection();
        MakeNormals();
    }

    void Runtime::WorldRenderEnd(void*)
    {
        if (m_depthBound)
        {
            m_gpu.UnbindDepth();
            m_depthBound = false;
            if (m_stage < WXL_SCENE_STAGE_COMPLETE) m_stage = WXL_SCENE_STAGE_COMPLETE; // OnWorldSceneEnd did not come
        }
        const int mode = m_settings ? m_settings->Debug : 0;
        if (mode <= 0 || !Active() || !m_hasContent || !m_targets.Ready()) return;
        if (!m_projection.valid) CaptureProjection();
        if (mode == 1) m_gpu.DrawDebug(0, m_projection, m_settings->DebugRange);
        else if (mode == 2)
        {
            if (!m_normalsTried) MakeNormals();
            if (m_normalsMade) m_gpu.DrawDebug(1, m_projection, m_settings->DebugRange);
        }
        if (m_debugLogged++ == 0) wxl::Log::Info("scene: debug view {} on", mode == 1 ? "depth" : "normals");
    }

    void Runtime::FrameEnd()
    {
        // The INTZ surface must never reach the interface or the next frame's other passes as the depth buffer.
        if (m_gpu.DepthBound())
        {
            m_gpu.UnbindDepth();
            m_depthBound = false;
        }
    }

    void Runtime::DeviceLost(void* rawParams)
    {
        ++m_resetsBegun;
        if (Worth(m_resetsBegun))
        {
            auto* device = m_gpu.Device();
            wxl::Log::Info("scene: Reset begins ({} so far, TestCooperativeLevel {}); ours still alive: {}", m_resetsBegun,
                           device ? Hex(static_cast<uint32_t>(device->TestCooperativeLevel())) : std::string("-"), m_gpu.Alive());
        }
        ReleaseEverything();

        auto* params = static_cast<D3DPRESENT_PARAMETERS*>(rawParams);
        if (params && m_settings && m_settings->DropMultisampling && params->MultiSampleType != D3DMULTISAMPLE_NONE)
        {
            if (!m_msaaDropLogged)
            {
                m_msaaDropLogged = true;
                wxl::Log::Info("scene: reset with {}x multisampling taken out (DropMultisampling), so the depth can be read",
                               MultisampleCount(static_cast<uint32_t>(params->MultiSampleType)));
            }
            params->MultiSampleType    = D3DMULTISAMPLE_NONE;
            params->MultiSampleQuality = 0;
        }
    }

    void Runtime::ClientReleasing(void* engine, int32_t freeTextures)
    {
        ++m_releases;
        ++m_releaseDepth;
        void** slot   = DepthSlot();
        void*  before = slot ? *slot : nullptr;
        // The client's device now (ours may be one it destroyed already, never to be called).
        auto* device = engine ? static_cast<IDirect3DDevice9*>(
                                    wxl::game::gxdevice::Field<void*>(engine, off::CGxDeviceD3d::fields::m_d3dDevice))
                              : nullptr;
        if (Worth(m_releases))
        {
            const char*    holder  = !before ? "null" : m_gpu.IsDepthSurface(before) ? "our INTZ surface" :
                                     m_gpu.IsSavedSurface(before) ? "the client's own surface" : "a surface not ours";
            uint32_t       begins  = 0;
            const std::string stack = ClientCallers(begins);
            wxl::Log::Info("scene: the client releases its device resources ({}, call {}, {} running, Reset reached the core {} "
                           "time(s) so far, TestCooperativeLevel {}): the default-depth pointer holds {} ({}); ours alive: {}; "
                           "{} ISceneBegin frame(s) on the stack",
                           freeTextures ? "the device goes" : "for a Reset", m_releases, m_releaseDepth, m_resetsBegun,
                           device ? Hex(static_cast<uint32_t>(device->TestCooperativeLevel())) : std::string("-"), holder,
                           Hex(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(before))), m_gpu.Alive(), begins);
            wxl::Log::Info("scene: client return addresses, innermost first (call {}): {}", m_releases, stack);
        }

        // The client releases the pointer it keeps next: it must hold its own surface, and nothing of ours may be
        // left on the device for the Reset that follows. Ours are released on the device that made them, while it
        // still lives; when it is not the client's any more it was destroyed and nothing of it is touched.
        // The occlusion's targets, copies, queries and timers too, by the same rule.
        const std::string occlusion = OcclusionRuntime::Get().ClientReleasing(device, freeTextures != 0);
        if (Worth(m_releases))
            wxl::Log::Info("scene: the occlusion's objects released before the client's release (call {}): were alive: {}", m_releases, occlusion);
        if (m_gpu.Device() && m_gpu.Device() != device)
        {
            wxl::Log::Warn("scene: the client's device is not the one the scene used: its resources are forgotten, not released");
            m_gpu.AbandonDevice();
        }
        ReleaseEverything();
        // The device goes (IDestroyD3d): forget it; the next one is probed at its first frame.
        if (freeTextures) m_gpu.ForgetDevice();

        void* after = slot ? *slot : nullptr;
        if (after != before && Worth(m_releases))
            wxl::Log::Info("scene: the default-depth pointer given back before the client's release: {} -> {}",
                           Hex(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(before))),
                           Hex(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(after))));
    }

    void Runtime::ClientReleased()
    {
        if (m_releaseDepth) --m_releaseDepth;
        if (!Worth(m_releases)) return;
        void** slot = DepthSlot();
        wxl::Log::Info("scene: the client's release returned (call {}); its default-depth pointer is now {}", m_releases,
                       Hex(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(slot ? *slot : nullptr))));
    }

    void Runtime::ReleaseEverything()
    {
        m_depthBound   = false;
        m_hasContent   = false;
        m_normalsTried = false;
        m_normalsMade  = false;
        m_stage        = WXL_SCENE_STAGE_NONE;
        m_gpu.UnbindDepth();
        m_targets.DeviceLost(); // releases the depth, the normals and the state block
        m_gpu.ReleaseDeviceObjects();
        m_statusLogged = false;
    }

    void Runtime::DeviceReset()
    {
        m_targets.DeviceReset();
        m_projection = Projection{};
        // The format check depends on the new back buffer: ask again.
        if (m_gpu.Device())
        {
            Capabilities caps;
            if (m_gpu.Probe(m_gpu.Device(), caps))
            {
                m_caps = caps;
                m_targets.SetIntzSupported(caps.intz);
                if (!m_msaaDropLogged || caps.samples > 1)
                    wxl::Log::Info("scene: device reset, back buffer {}x{}, multisampling {}x", caps.width, caps.height,
                                   MultisampleCount(caps.samples));
            }
        }
    }

    bool Runtime::Valid() const
    {
        return Active() && m_targets.Ready() && m_hasContent && m_projection.valid;
    }

    uint32_t Runtime::Frame(WXL_SceneFrame* out)
    {
        if (!out || out->structSize < sizeof(uint32_t) * 2) return 0;
        WXL_SceneFrame frame;
        std::memset(&frame, 0, sizeof frame);
        frame.structSize   = sizeof frame;
        frame.status       = static_cast<uint32_t>(m_targets.GetStatus());
        frame.valid        = Valid() ? 1u : 0u;
        frame.stage        = m_stage;
        frame.frame        = m_frame;
        frame.generation   = m_targets.Generation();
        frame.width        = m_targets.Width();
        frame.height       = m_targets.Height();
        frame.normalWidth  = m_targets.NormalWidth();
        frame.normalHeight = m_targets.NormalHeight();
        frame.normalsReady = m_normalsMade ? 1u : 0u;
        frame.xScale       = m_projection.xScale;
        frame.yScale       = m_projection.yScale;
        frame.projA        = m_projection.a;
        frame.projB        = m_projection.b;
        frame.zMin         = m_projection.zMin;
        frame.zMax         = m_projection.zMax;
        frame.nearZ        = m_projection.Near();
        frame.farZ         = m_projection.Far();
        frame.viewport[0]  = m_window.u0;
        frame.viewport[1]  = m_window.v0;
        frame.viewport[2]  = m_window.u1;
        frame.viewport[3]  = m_window.v1;
        const uint32_t size = std::min<uint32_t>(out->structSize, sizeof frame);
        std::memcpy(out, &frame, size);
        out->structSize = size;
        return frame.valid;
    }

    void* Runtime::DepthTexture()
    {
        return Valid() ? static_cast<void*>(m_gpu.DepthTexture()) : nullptr;
    }

    bool Runtime::CaptureNormals()
    {
        if (!Valid() || m_stage < WXL_SCENE_STAGE_OPAQUE) return false;
        return MakeNormals();
    }

    void* Runtime::NormalTexture()
    {
        return CaptureNormals() ? static_cast<void*>(m_gpu.NormalTexture()) : nullptr;
    }

    float Runtime::Linearize(float raw)
    {
        if (!m_projection.valid) return 0.0f;
        return LinearizeDepth(m_projection, raw, m_projection.Far());
    }

    bool Runtime::ViewPosition(float u, float v, float raw, float out[3])
    {
        out[0] = out[1] = out[2] = 0.0f;
        if (!m_projection.valid) return false;
        const float z = LinearizeDepth(m_projection, raw, m_projection.Far());
        const Vec3  p = scene::ViewPosition(m_projection, u, v, z);
        out[0] = p.x;
        out[1] = p.y;
        out[2] = p.z;
        return true;
    }
}
