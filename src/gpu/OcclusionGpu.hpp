// SPDX-License-Identifier: GPL-3.0-or-later
// The Direct3D 9 side of the occlusion: the pass that makes a snapshot of blocks from the INTZ depth, its copy to the
// CPU through a ring of system-memory surfaces read back only once an event query says the GPU is done (never waited
// for), the occlusion queries of the verifier, the debug boxes and the GPU timestamps. Every pass of it saves the
// device's state in a state block (CreateStateBlock: never BeginStateBlock, which writes the device's vtable back and
// takes out the core's Reset and Present detours) and applies it after: the client's device is a pure device, its cached state stays
// exactly what it was.

#pragma once

#include "occlusion/Occlusion.hpp"
#include "occlusion/Verify.hpp"
#include "scene/Depth.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct IDirect3DDevice9;
struct IDirect3DTexture9;
struct IDirect3DSurface9;
struct IDirect3DStateBlock9;
struct IDirect3DVertexDeclaration9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;
struct IDirect3DQuery9;

namespace scene
{
    class OcclusionGpu final : public occlusion::QueryPort
    {
    public:
        static constexpr uint32_t kSlots   = 3;   ///< snapshots in flight
        static constexpr uint32_t kQueries = 128; ///< occlusion queries
        static constexpr uint32_t kBlock   = 8;   ///< pixels per texel side (the program's kBlock)
        static constexpr uint32_t kTimers  = 4;
        static constexpr uint32_t kTimerRing = 6;

        ~OcclusionGpu() override;

        /// Asks the device what the occlusion needs: the G32R32F target, event and occlusion queries. False when
        /// something is missing (`why` says what).
        bool Probe(IDirect3DDevice9* device, const char*& why);
        IDirect3DDevice9* Device() const { return m_device; }
        bool Timestamps() const { return m_timestamps; }

        /// Draws the blocks of the viewport `x0, y0, width, height` (pixels) of the INTZ `depth`, linearised by
        /// `projection`, into a free slot and orders its copy. Returns the slot, or -1 (none free, or a failure).
        int Snapshot(IDirect3DTexture9* depth, uint32_t x0, uint32_t y0, uint32_t width, uint32_t height,
                     const Projection& projection, uint32_t& gridWidth, uint32_t& gridHeight);
        /// Whether the copy of `slot` is done (asked without waiting).
        bool Done(int slot);
        /// Reads a done slot into `near` and `far` (width * height each) and frees it. False when it cannot be read.
        bool Read(int slot, std::vector<float>& nearZ, std::vector<float>& farZ);
        void Free(int slot);
        uint32_t Pending() const;
        /// The CPU time GetRenderTargetData took the last time, in microseconds (it must not wait for the GPU).
        float CopyMicroseconds() const { return m_copyMicroseconds; }
        float CopyMicrosecondsWorst() const { return m_copyWorst; }

        /// The verification: the boxes are drawn relative to `eye` with `toClip` (eye-relative world to clip space),
        /// against the depth buffer that is bound, colour writes off. Between Open and Close only.
        bool OpenQueries(const occlusion::Mat4& worldToClip, const double eye[3]);
        void CloseQueries();
        // QueryPort
        bool Begin(uint32_t& handle) override;
        void Draw(const float boxMin[3], const float boxMax[3]) override;
        void End(uint32_t handle) override;
        int  Read(uint32_t handle, uint32_t& pixels) override;
        void Drop(uint32_t handle) override;

        struct DebugBox
        {
            float    min[3], max[3];
            uint32_t argb;
        };
        /// The boxes as lines over whatever is bound, no depth test.
        void DrawBoxes(const std::vector<DebugBox>& boxes, const occlusion::Mat4& worldToClip, const double eye[3]);

        void TimerBegin(uint32_t slot);
        void TimerEnd(uint32_t slot);
        /// Adds the timers read back since the last call to `milliseconds` and `readings` (per slot).
        void PollTimers(double milliseconds[kTimers], uint32_t readings[kTimers]);

        /// What lives in the default pool or depends on the device: released before a Reset, made again on demand.
        void ReleaseAll();
        /// The device is about to be destroyed (everything released first): forgets it; the next one is probed afresh.
        void ForgetDevice();
        /// The device is gone already: drops every pointer of it without calling it.
        void AbandonDevice();
        /// What of ours lives on the device now, for the log: "nothing" when nothing does.
        std::string Alive() const;

    private:
        bool MakePrograms();
        bool MakeBlock();
        bool MakeTarget(uint32_t width, uint32_t height);
        void SetBoxState(const occlusion::Mat4& worldToClip, const double eye[3], bool queries);

        struct Slot
        {
            IDirect3DSurface9* copy = nullptr;
            IDirect3DQuery9*   event = nullptr;
            bool               pending = false;
            uint32_t           width = 0, height = 0;
        };
        struct Timer
        {
            IDirect3DQuery9* disjoint = nullptr;
            IDirect3DQuery9* frequency = nullptr;
            IDirect3DQuery9* begin = nullptr;
            IDirect3DQuery9* end = nullptr;
            int state = 0; // 0 free, 1 begun, 2 ended (to read)
        };

        IDirect3DDevice9*            m_device = nullptr;
        bool                         m_probed = false, m_supported = false, m_timestamps = false;
        IDirect3DTexture9*           m_target = nullptr;
        IDirect3DSurface9*           m_targetSurface = nullptr;
        uint32_t                     m_targetWidth = 0, m_targetHeight = 0;
        Slot                         m_slots[kSlots];
        IDirect3DQuery9*             m_queries[kQueries] = {};
        bool                         m_queryBusy[kQueries] = {};
        Timer                        m_timers[kTimers][kTimerRing];
        uint32_t                     m_timerNext[kTimers] = {};
        IDirect3DStateBlock9*        m_block = nullptr;
        IDirect3DVertexDeclaration9* m_quadDeclaration = nullptr;
        IDirect3DVertexDeclaration9* m_boxDeclaration = nullptr;
        IDirect3DVertexShader9*      m_quadVertex = nullptr;
        IDirect3DPixelShader9*       m_blocks = nullptr;
        IDirect3DVertexShader9*      m_boxVertex = nullptr;
        IDirect3DPixelShader9*       m_boxPixel = nullptr;
        bool                         m_programsFailed = false;
        bool                         m_queriesOpen = false;
        double                       m_eye[3] = { 0, 0, 0 };
        float                        m_copyMicroseconds = 0.0f, m_copyWorst = 0.0f;
    };
}
