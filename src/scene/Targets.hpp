// SPDX-License-Identifier: GPL-3.0-or-later
// The life of the scene's GPU targets (the readable depth and the normals), with no device: what exists, for what size,
// and what a lost device, a reset, a resize or a multisampled backbuffer does to it. The D3D9 side only implements Gpu.

#pragma once

#include <cstdint>

namespace scene
{
    /// What the targets need from a device. Creating answers false when the device refused.
    class Gpu
    {
    public:
        virtual ~Gpu() = default;
        virtual bool CreateDepth(uint32_t width, uint32_t height)   = 0;
        virtual bool CreateNormals(uint32_t width, uint32_t height) = 0;
        /// Releases every default-pool resource (depth, normals, anything made from them). Safe when there are none.
        virtual void ReleaseAll() = 0;
    };

    enum class Status
    {
        Off,          ///< switched off by the setting
        Waiting,      ///< no world pass seen yet, or none since the last reset
        Ready,        ///< the targets exist for the current size
        Lost,         ///< the device is lost: nothing exists until it is reset
        NoIntz,       ///< the device cannot make a readable depth surface
        Multisampled, ///< the colour target is multisampled (and the opt-in is off); a readable depth cannot match it
        Failed,       ///< creating the targets failed for this size, or the programs did not compile
    };

    const char* StatusName(Status status);

    struct Config
    {
        bool     enabled       = true;
        bool     normals       = true; ///< make the normal target at all
        uint32_t normalDivisor = 1;    ///< the normal target is 1/n of the depth's size, per side (1..4)
        bool     multisampled  = false; ///< go ahead with a multisampled colour target: undefined by D3D9, see Runtime
    };

    class Targets
    {
    public:
        explicit Targets(Gpu& gpu) : m_gpu(gpu) {}

        /// Whether the device can make an INTZ depth surface (known once the device is up).
        void SetIntzSupported(bool supported);
        void Configure(const Config& config);

        /// The world pass starts, drawing into a colour target of this size and multisample count (0 or 1: none). Makes the
        /// targets when they are missing or the size changed. True when the depth target can be bound this frame.
        bool BeginFrame(uint32_t width, uint32_t height, uint32_t samples);

        /// Before IDirect3DDevice9::Reset: releases everything. Idempotent.
        void DeviceLost();
        /// After a successful Reset: the targets are made again by the next BeginFrame, for whatever size it brings.
        void DeviceReset();

        Status   GetStatus() const { return m_status; }
        bool     Ready() const { return m_status == Status::Ready; }
        uint32_t Width() const { return m_width; }
        uint32_t Height() const { return m_height; }
        uint32_t NormalWidth() const { return m_normalWidth; }
        uint32_t NormalHeight() const { return m_normalHeight; }
        /// Counts up each time the targets were made again (a consumer holding a texture of its own can compare).
        uint32_t Generation() const { return m_generation; }

    private:
        void Release();

        Gpu&     m_gpu;
        Config   m_config;
        bool     m_intz = false;
        bool     m_lost = false;
        Status   m_status = Status::Waiting;
        uint32_t m_width = 0, m_height = 0;
        uint32_t m_normalWidth = 0, m_normalHeight = 0;
        uint32_t m_generation = 0;
        uint32_t m_failures = 0;
        uint32_t m_failedWidth = 0, m_failedHeight = 0;
    };
}
