// SPDX-License-Identifier: GPL-3.0-or-later
// When the scene takes the occluders' depth and which boxes it leaves out, with no client and no device. The scene takes
// the snapshot itself, once a frame, at the end of the client's map object groups pass, while some consumer tests boxes;
// the consumers name, during that pass, the boxes of what may move or is seen through.

#pragma once

#include <wxl/abi/SceneOcclusion.h>

#include <cstdint>
#include <vector>

namespace scene::occlusion
{
    /// The camera the client draws the world with, as the snapshot and BeginFrame take it: `clientView` is the top of the
    /// client's view transform stack (the world as seen from the origin, translated by the camera position `camera`), and
    /// `out` takes the world into view space. 16 floats, row-major, Direct3D's convention.
    void WorldToView(const float clientView[16], const float camera[3], float out[16]);

    class CapturePlan
    {
    public:
        /// Frames after the last box tested during which the snapshots go on: as long as a snapshot stays usable
        /// (Params::maxAge), so a consumer that tests now and then finds one.
        static constexpr uint32_t kDemandFrames = WXL_OCCLUSION_DEMAND_FRAMES;

        /// A world pass begins: the boxes named for the last one and its capture mark are forgotten.
        void NewFrame(uint32_t frame);
        /// A consumer tested a box in this frame.
        void NoteTest();
        /// `count` boxes (6 floats each) this frame's snapshot leaves out; they add up. More than
        /// WXL_OCCLUSION_MAX_EXCLUDED a frame: the frame has no snapshot (Take answers false).
        void Exclude(const float* boxes, uint32_t count);

        /// Whether a snapshot is due: a box was tested in this frame or in the kDemandFrames before it, and the frame's
        /// snapshot was not tried yet.
        bool Due() const;
        /// The frame's snapshot is tried: `boxes` takes the boxes named so far and the mark is set. False, and `boxes`
        /// empty, when too many were named.
        bool Take(std::vector<float>& boxes);

        /// The occlusion's frames start over (the device was lost, the world changed): no demand known.
        void Reset();

        uint32_t Named() const { return static_cast<uint32_t>(m_boxes.size() / 6); }

    private:
        std::vector<float> m_boxes;
        uint32_t           m_frame = 0, m_testedFrame = 0;
        bool               m_tested = false, m_taken = false, m_overflow = false;
    };
}
