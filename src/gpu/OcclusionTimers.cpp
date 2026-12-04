// SPDX-License-Identifier: GPL-3.0-or-later
// The GPU timestamps of the occlusion: a ring of query sets per slot, read back without waiting.

#include "gpu/OcclusionGpu.hpp"

#include "gpu/Com.hpp"

#include <windows.h>
#include <d3d9.h>

namespace scene
{
    void OcclusionGpu::TimerBegin(uint32_t slot)
    {
        if (slot >= kTimers || !m_device || !m_timestamps) return;
        Timer& t = m_timers[slot][m_timerNext[slot]];
        if (t.state != 0) return; // the ring is full of readings not back yet: this frame is not timed
        if (!t.disjoint)
        {
            if (FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &t.disjoint)) ||
                FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &t.frequency)) ||
                FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &t.begin)) ||
                FAILED(m_device->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &t.end)))
            {
                Release(t.disjoint), Release(t.frequency), Release(t.begin), Release(t.end);
                m_timestamps = false;
                return;
            }
        }
        t.disjoint->Issue(D3DISSUE_BEGIN);
        t.begin->Issue(D3DISSUE_END);
        t.state = 1;
    }

    void OcclusionGpu::TimerEnd(uint32_t slot)
    {
        if (slot >= kTimers || !m_timestamps) return;
        Timer& t = m_timers[slot][m_timerNext[slot]];
        if (t.state != 1) return;
        t.end->Issue(D3DISSUE_END);
        t.frequency->Issue(D3DISSUE_END);
        t.disjoint->Issue(D3DISSUE_END);
        t.state            = 2;
        m_timerNext[slot]  = (m_timerNext[slot] + 1) % kTimerRing;
    }

    void OcclusionGpu::PollTimers(double milliseconds[kTimers], uint32_t readings[kTimers])
    {
        for (uint32_t slot = 0; slot < kTimers; ++slot)
            for (Timer& t : m_timers[slot])
            {
                if (t.state != 2) continue;
                BOOL    disjoint = TRUE;
                UINT64  frequency = 0, begin = 0, end = 0;
                if (t.disjoint->GetData(&disjoint, sizeof disjoint, 0) != S_OK) continue;
                if (t.frequency->GetData(&frequency, sizeof frequency, 0) != S_OK) continue;
                if (t.begin->GetData(&begin, sizeof begin, 0) != S_OK) continue;
                if (t.end->GetData(&end, sizeof end, 0) != S_OK) continue;
                t.state = 0;
                if (disjoint || !frequency || end < begin) continue;
                milliseconds[slot] += static_cast<double>(end - begin) * 1000.0 / static_cast<double>(frequency);
                ++readings[slot];
            }
    }
}
