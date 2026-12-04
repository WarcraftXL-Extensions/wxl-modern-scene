// SPDX-License-Identifier: GPL-3.0-or-later

#include "scene/Targets.hpp"

#include <algorithm>

namespace scene
{
    namespace
    {
        /// A failing size is tried this many times in a row, then left alone until the size changes or the device resets.
        constexpr uint32_t kMaxFailures = 3;
    }

    const char* StatusName(Status status)
    {
        switch (status)
        {
            case Status::Off: return "off";
            case Status::Waiting: return "waiting";
            case Status::Ready: return "ready";
            case Status::Lost: return "device lost";
            case Status::NoIntz: return "no INTZ";
            case Status::Multisampled: return "multisampled backbuffer";
            case Status::Failed: return "creation failed";
        }
        return "?";
    }

    void Targets::SetIntzSupported(bool supported)
    {
        m_intz = supported;
    }

    void Targets::Configure(const Config& config)
    {
        Config next = config;
        next.normalDivisor = std::min<uint32_t>(4, std::max<uint32_t>(1, next.normalDivisor));
        const bool changed = next.normals != m_config.normals || next.normalDivisor != m_config.normalDivisor ||
                             next.multisampled != m_config.multisampled;
        m_config = next;
        if (!m_config.enabled)
        {
            if (m_status != Status::Off) Release();
            m_status = Status::Off;
        }
        else if (changed)
        {
            Release(); // remade by the next frame with the new shape
            if (m_status != Status::Lost) m_status = Status::Waiting;
        }
        else if (m_status == Status::Off)
            m_status = m_lost ? Status::Lost : Status::Waiting;
    }

    void Targets::Release()
    {
        m_gpu.ReleaseAll();
        m_width = m_height = m_normalWidth = m_normalHeight = 0;
    }

    bool Targets::BeginFrame(uint32_t width, uint32_t height, uint32_t samples)
    {
        if (!m_config.enabled)
        {
            m_status = Status::Off;
            return false;
        }
        if (m_lost)
        {
            m_status = Status::Lost;
            return false;
        }
        if (!m_intz)
        {
            m_status = Status::NoIntz;
            return false;
        }
        if (samples > 1 && !m_config.multisampled)
        {
            // A depth surface must be multisampled like the colour target it is bound with, and INTZ cannot be.
            if (m_status != Status::Multisampled) Release();
            m_status = Status::Multisampled;
            return false;
        }
        if (width == 0 || height == 0)
        {
            m_status = Status::Waiting;
            return false;
        }
        if (m_status == Status::Ready && width == m_width && height == m_height) return true;

        if (m_status == Status::Failed && width == m_failedWidth && height == m_failedHeight && m_failures >= kMaxFailures)
            return false;

        Release();
        const uint32_t nw = std::max<uint32_t>(1, width / m_config.normalDivisor);
        const uint32_t nh = std::max<uint32_t>(1, height / m_config.normalDivisor);
        bool           ok = m_gpu.CreateDepth(width, height);
        if (ok && m_config.normals) ok = m_gpu.CreateNormals(nw, nh);
        if (!ok)
        {
            m_gpu.ReleaseAll();
            m_failures    = (width == m_failedWidth && height == m_failedHeight) ? m_failures + 1 : 1;
            m_failedWidth = width;
            m_failedHeight = height;
            m_status      = Status::Failed;
            return false;
        }
        m_width        = width;
        m_height       = height;
        m_normalWidth  = m_config.normals ? nw : 0;
        m_normalHeight = m_config.normals ? nh : 0;
        m_failures     = 0;
        ++m_generation;
        m_status = Status::Ready;
        return true;
    }

    void Targets::DeviceLost()
    {
        Release();
        m_lost = true;
        if (m_config.enabled) m_status = Status::Lost;
    }

    void Targets::DeviceReset()
    {
        m_lost     = false;
        m_failures = 0;
        if (m_config.enabled) m_status = Status::Waiting;
    }
}
