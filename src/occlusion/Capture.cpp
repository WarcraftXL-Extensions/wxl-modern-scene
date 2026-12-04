// SPDX-License-Identifier: GPL-3.0-or-later

#include "occlusion/Capture.hpp"

#include "occlusion/Occlusion.hpp"

#include <cstddef>
#include <utility>

namespace scene::occlusion
{
    static_assert(CapturePlan::kDemandFrames == Params{}.maxAge, "a snapshot is taken for as long as one stays usable");

    void WorldToView(const float clientView[16], const float camera[3], float out[16])
    {
        // p_view = (p - camera) * V: the rows of V, and a translation row of V's minus camera * V.
        for (int i = 0; i < 12; ++i) out[i] = clientView[i];
        for (int c = 0; c < 4; ++c)
            out[12 + c] = clientView[12 + c] - (camera[0] * clientView[c] + camera[1] * clientView[4 + c] + camera[2] * clientView[8 + c]);
    }

    void CapturePlan::NewFrame(uint32_t frame)
    {
        m_frame    = frame;
        m_taken    = false;
        m_overflow = false;
        m_boxes.clear();
    }

    void CapturePlan::NoteTest()
    {
        m_tested      = true;
        m_testedFrame = m_frame;
    }

    void CapturePlan::Exclude(const float* boxes, uint32_t count)
    {
        if (!boxes || !count || m_overflow) return;
        if (count > WXL_OCCLUSION_MAX_EXCLUDED || Named() + count > WXL_OCCLUSION_MAX_EXCLUDED)
        {
            m_overflow = true;
            m_boxes.clear();
            return;
        }
        m_boxes.insert(m_boxes.end(), boxes, boxes + static_cast<std::size_t>(count) * 6);
    }

    bool CapturePlan::Due() const
    {
        return m_tested && !m_taken && m_frame - m_testedFrame <= kDemandFrames;
    }

    bool CapturePlan::Take(std::vector<float>& boxes)
    {
        m_taken = true;
        boxes.clear();
        if (m_overflow) return false;
        boxes = std::move(m_boxes);
        m_boxes.clear();
        return true;
    }

    void CapturePlan::Reset()
    {
        m_tested = false;
        m_boxes.clear();
        m_overflow = false;
    }
}
