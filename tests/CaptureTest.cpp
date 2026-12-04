// SPDX-License-Identifier: GPL-3.0-or-later
// When the scene takes the occluders' depth and what it leaves out, with no client and no device: the camera made from the
// client's view, the plan of a frame's snapshot (demand, once a frame, the boxes named), the Exclude member of
// wxl.scene.occlusion (its slot, its wrapper), and the horizon budget members of wxl.scene (the table, the wrapper, a
// table older than they are).

#include "Check.hpp"

#include "occlusion/Capture.hpp"
#include "scene/Horizon.hpp"

#include <wxl/Scene.hpp>
#include <wxl/SceneOcclusion.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace
{
    using check::Check;
    using scene::occlusion::CapturePlan;

    void Camera()
    {
        // The client's view stack holds the rotation and a translation of its own; the camera position is taken off.
        const float client[16] = { 0, 0, 1, 0,   1, 0, 0, 0,   0, 1, 0, 0,   2, 3, 4, 1 };
        const float camera[3]  = { 10, 20, 30 };
        float view[16];
        scene::occlusion::WorldToView(client, camera, view);
        bool rows = true;
        for (int i = 0; i < 12; ++i) rows = rows && view[i] == client[i];
        Check(rows, "the view keeps the client's rotation rows");
        // The camera's own position maps to the view-space origin of its own translation: (p - camera) * V, p = camera.
        float eye[4] = { camera[0], camera[1], camera[2], 1.0f }, out[4] = {};
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) out[c] += eye[r] * view[r * 4 + c];
        Check(out[0] == client[12] && out[1] == client[13] && out[2] == client[14] && out[3] == 1.0f,
              "the camera position lands on the client's own translation");
        // A point one yard along the first world axis from the camera moves by the first row.
        float step[4] = { camera[0] + 1, camera[1], camera[2], 1.0f }, moved[4] = {};
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) moved[c] += step[r] * view[r * 4 + c];
        Check(moved[0] == out[0] + client[0] && moved[1] == out[1] + client[1] && moved[2] == out[2] + client[2],
              "a point beside the camera moves as the client's rotation says");
    }

    void Demand()
    {
        CapturePlan plan;
        plan.NewFrame(100);
        Check(!plan.Due(), "no box tested yet: no snapshot");
        plan.NoteTest();
        Check(plan.Due(), "a box tested this frame: a snapshot is due");
        std::vector<float> boxes;
        Check(plan.Take(boxes) && boxes.empty(), "taken, with no box named");
        Check(!plan.Due(), "once a frame: not due again after the attempt");

        plan.NewFrame(101);
        Check(plan.Due(), "the next frame: due while the test is recent");
        plan.NewFrame(100 + CapturePlan::kDemandFrames);
        Check(plan.Due(), "the last frame of the demand window: still due");
        plan.NewFrame(100 + CapturePlan::kDemandFrames + 1);
        Check(!plan.Due(), "past the window: no snapshot until a box is tested again");
        plan.NoteTest();
        Check(plan.Due(), "a test brings the snapshots back");

        plan.Reset();
        Check(!plan.Due(), "after a reset the demand is not known");
        plan.NoteTest();
        plan.NewFrame(500);
        plan.NoteTest();
        plan.Reset();
        plan.NewFrame(501);
        Check(!plan.Due(), "a reset forgets a test of the frame before");
    }

    void Named()
    {
        CapturePlan plan;
        plan.NewFrame(1);
        plan.NoteTest();
        const float a[6] = { 0, 1, 2, 3, 4, 5 };
        const float two[12] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17 };
        plan.Exclude(a, 1);
        plan.Exclude(nullptr, 3);
        plan.Exclude(two, 0);
        plan.Exclude(two, 2);
        Check(plan.Named() == 3, "boxes add up; a null list or a count of 0 names none");
        std::vector<float> boxes;
        Check(plan.Take(boxes) && boxes.size() == 18, "the snapshot takes them all");
        bool order = true;
        for (size_t k = 0; k < boxes.size(); ++k) order = order && boxes[k] == static_cast<float>(k);
        Check(order, "in the order they were named, six floats a box");
        Check(plan.Named() == 0, "and the plan holds none after");

        plan.NewFrame(2);
        plan.Exclude(a, 1);
        plan.NewFrame(3);
        plan.NoteTest();
        Check(plan.Named() == 0 && plan.Take(boxes) && boxes.empty(), "boxes named in a frame that took no snapshot are forgotten at the next");

        // Too many: no snapshot that frame, rather than one that lets an unnamed box occlude.
        plan.NewFrame(4);
        plan.NoteTest();
        std::vector<float> many(static_cast<size_t>(WXL_OCCLUSION_MAX_EXCLUDED) * 6, 1.0f);
        plan.Exclude(many.data(), WXL_OCCLUSION_MAX_EXCLUDED);
        Check(plan.Named() == WXL_OCCLUSION_MAX_EXCLUDED, "the most boxes a frame keeps are kept");
        plan.Exclude(a, 1);
        Check(!plan.Take(boxes) && boxes.empty() && plan.Named() == 0, "one more: the frame has no snapshot, nothing is kept");
        plan.NewFrame(5);
        plan.NoteTest();
        plan.Exclude(many.data(), WXL_OCCLUSION_MAX_EXCLUDED + 1);
        Check(!plan.Take(boxes), "a single call of more than the most: no snapshot either");
        plan.NewFrame(6);
        plan.NoteTest();
        plan.Exclude(a, 1);
        Check(plan.Take(boxes) && boxes.size() == 6, "the next frame is clean");
    }

    // A made-up wxl.scene.occlusion that hands the boxes to a plan.
    CapturePlan g_plan;
    uint32_t __cdecl BeginFrame(const float*, const float*) { return 0; }
    uint32_t __cdecl TestBox(const float*, const float*, uint32_t, uint32_t) { return 0; }
    void __cdecl Exclude(const float* boxes, uint32_t count) { g_plan.Exclude(boxes, count); }
    uint32_t __cdecl TakeMissed(uint32_t, uint32_t*, uint32_t) { return 0; }
    uint32_t __cdecl GetStats(WXL_OcclusionStats*, uint32_t) { return 1; }
    void __cdecl DebugBox(const float*, const float*, uint32_t) {}
    void __cdecl GpuTimer(uint32_t) {}

    void OcclusionTable()
    {
        // Exclude took the slot of Capture, between TestBox and TakeMissed: a consumer built for the table finds the others
        // where they were.
        static_assert(offsetof(WXL_SceneOcclusionApi, Exclude) == offsetof(WXL_SceneOcclusionApi, TestBox) + sizeof(void*) &&
                      offsetof(WXL_SceneOcclusionApi, TakeMissed) == offsetof(WXL_SceneOcclusionApi, Exclude) + sizeof(void*),
                      "Exclude sits between TestBox and TakeMissed");
        static_assert(sizeof(WXL_SceneOcclusionApi) == 2 * sizeof(uint32_t) + 8 * sizeof(void*), "eight members: Exclude replaced one, none added");
        const WXL_SceneOcclusionApi table = { sizeof(WXL_SceneOcclusionApi), WXL_SCENE_OCCLUSION_API_VERSION, &BeginFrame, &TestBox,
                                              &Exclude, &TakeMissed, &GetStats, &DebugBox, &GpuTimer, &GpuTimer };
        const wxl::SceneOcclusion occlusion(&table);
        g_plan.NewFrame(1);
        const float box[6] = { 1, 2, 3, 4, 5, 6 };
        occlusion.Exclude(box, 1);
        occlusion.Exclude(box, 1);
        std::vector<float> boxes;
        Check(g_plan.Take(boxes) && boxes.size() == 12 && boxes[0] == 1 && boxes[11] == 6,
              "the wrapper hands the boxes to the table's member, as often as called");
    }

    // The members of a made-up wxl.scene around the budget's.
    uint32_t __cdecl GetFrame(WXL_SceneFrame*) { return 0; }
    void* __cdecl NoTexture() { return nullptr; }
    uint32_t __cdecl NoNormals() { return 0; }
    float __cdecl Linearize(float raw) { return raw; }
    uint32_t __cdecl ViewPosition(float, float, float, float out[3])
    {
        out[0] = out[1] = out[2] = 0.0f;
        return 0;
    }
    uint32_t g_olderCalls = 0;
    void __cdecl OlderSet(uint32_t) { ++g_olderCalls; }

    void HorizonBudget()
    {
        static_assert(offsetof(WXL_SceneApi, SetHorizonBudget) == offsetof(WXL_SceneApi, ViewPosition) + sizeof(void*) &&
                      offsetof(WXL_SceneApi, GetHorizonBudget) == offsetof(WXL_SceneApi, SetHorizonBudget) + sizeof(void*) &&
                      sizeof(WXL_SceneApi) == offsetof(WXL_SceneApi, GetHorizonBudget) + sizeof(void*),
                      "the two members are appended, in this order");
        const WXL_SceneApi table = { sizeof(WXL_SceneApi), WXL_SCENE_API_VERSION, &GetFrame, &NoTexture, &NoTexture, &NoNormals,
                                     &Linearize, &ViewPosition, &scene::horizon::SetBudget, &scene::horizon::Budget };
        const wxl::Scene service(&table);
        Check(service.CanHorizonBudget(), "the table has the horizon budget");
        Check(service.HorizonBudget() == WXL_SCENE_HORIZON_CLIENT_GROUPS && WXL_SCENE_HORIZON_CLIENT_GROUPS == 256u,
              "until someone sets it: the client's own 256");
        Check(service.SetHorizonBudget(0) && service.HorizonBudget() == 0, "0 is kept: no bound");
        Check(service.SetHorizonBudget(4096) && service.HorizonBudget() == 4096 && table.GetHorizonBudget() == 4096,
              "a bound is kept, and read the same through the table");
        Check(service.SetHorizonBudget(512) && service.HorizonBudget() == 512, "the last call wins");

        // A table of a scene that predates the members: its size stops before them.
        WXL_SceneApi older = table;
        older.structSize = static_cast<uint32_t>(offsetof(WXL_SceneApi, SetHorizonBudget));
        older.SetHorizonBudget = &OlderSet;
        const wxl::Scene old(&older);
        Check(!old.CanHorizonBudget() && !old.SetHorizonBudget(7) && g_olderCalls == 0,
              "an older table: nothing set, and the member is not called");
        Check(old.HorizonBudget() == WXL_SCENE_HORIZON_CLIENT_GROUPS, "an older table: the client's 256");
        const wxl::Scene none;
        Check(!none.CanHorizonBudget() && !none.SetHorizonBudget(7) && none.HorizonBudget() == WXL_SCENE_HORIZON_CLIENT_GROUPS,
              "no table: the same answers");
    }
}

int main()
{
    Camera();
    Demand();
    Named();
    OcclusionTable();
    HorizonBudget();
    return check::Finish();
}
