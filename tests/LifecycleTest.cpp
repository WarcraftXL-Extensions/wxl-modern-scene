// SPDX-License-Identifier: GPL-3.0-or-later
// The life of the scene's targets across a lost device, a reset, a resize and a multisampled back buffer, against a
// stand-in for the device that counts what exists and can refuse to create.

#include "scene/Targets.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const char* what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) ++g_failures;
    }

    class FakeGpu final : public scene::Gpu
    {
    public:
        bool CreateDepth(uint32_t w, uint32_t h) override
        {
            ++depthCalls;
            if (failDepth) return false;
            if (depth) ++leaks; // a depth made over one still alive
            depth = true;
            depthW = w;
            depthH = h;
            Track();
            return true;
        }
        bool CreateNormals(uint32_t w, uint32_t h) override
        {
            ++normalCalls;
            if (failNormals) return false;
            if (normals) ++leaks;
            normals = true;
            normalW = w;
            normalH = h;
            Track();
            return true;
        }
        void ReleaseAll() override
        {
            ++releases;
            depth = normals = false;
        }

        int Live() const { return (depth ? 1 : 0) + (normals ? 1 : 0); }
        void Track() { peak = std::max(peak, Live()); }

        bool     depth = false, normals = false;
        bool     failDepth = false, failNormals = false;
        uint32_t depthW = 0, depthH = 0, normalW = 0, normalH = 0;
        int      depthCalls = 0, normalCalls = 0, releases = 0, leaks = 0, peak = 0;
    };

    void TestMake()
    {
        FakeGpu       gpu;
        scene::Targets targets(gpu);
        Check(targets.GetStatus() == scene::Status::Waiting, "before any world pass the targets wait");
        Check(!targets.BeginFrame(1920, 1080, 1) && targets.GetStatus() == scene::Status::NoIntz && gpu.Live() == 0,
              "without INTZ nothing is made and the status says why");

        targets.SetIntzSupported(true);
        Check(targets.BeginFrame(1920, 1080, 1) && targets.Ready(), "with INTZ the first world pass makes the targets");
        Check(gpu.depthW == 1920 && gpu.depthH == 1080 && gpu.normalW == 1920 && gpu.normalH == 1080, "the depth and the normals have the screen's size");
        Check(gpu.Live() == 2 && targets.Generation() == 1, "two targets exist, generation 1");

        for (int i = 0; i < 100; ++i) targets.BeginFrame(1920, 1080, 1);
        Check(gpu.depthCalls == 1 && gpu.normalCalls == 1 && targets.Generation() == 1, "a hundred more frames of the same size make nothing");

        Check(targets.BeginFrame(2560, 1440, 1) && gpu.depthW == 2560 && gpu.normalW == 2560 && targets.Generation() == 2,
              "a new size makes the targets again");
        Check(gpu.leaks == 0 && gpu.peak == 2, "a resize releases the old ones first (never more than two alive)");
    }

    void TestDivisor()
    {
        FakeGpu       gpu;
        scene::Targets targets(gpu);
        targets.SetIntzSupported(true);
        scene::Config config;
        config.normalDivisor = 2;
        targets.Configure(config);
        targets.BeginFrame(1920, 1080, 1);
        Check(gpu.depthW == 1920 && gpu.normalW == 960 && gpu.normalH == 540 && targets.NormalWidth() == 960, "a divisor of 2 halves the normals, not the depth");

        config.normalDivisor = 9;
        targets.Configure(config);
        targets.BeginFrame(1920, 1080, 1);
        Check(gpu.normalW == 480 && gpu.normalH == 270, "a divisor past 4 is held at 4");

        config.normalDivisor = 1;
        config.normals       = false;
        targets.Configure(config);
        targets.BeginFrame(1920, 1080, 1);
        Check(gpu.depth && !gpu.normals && targets.NormalWidth() == 0 && targets.Ready(), "without normals only the depth exists");

        config.normalDivisor = 4;
        targets.Configure(config);
        targets.BeginFrame(3, 3, 1);
        Check(gpu.depthW == 3 && gpu.depth && !gpu.normals, "a tiny target with a divisor stays valid");
        config.normals = true;
        targets.Configure(config);
        targets.BeginFrame(3, 3, 1);
        Check(gpu.normalW == 1 && gpu.normalH == 1, "a normal target is never smaller than one pixel");
    }

    void TestLostAndReset()
    {
        FakeGpu       gpu;
        scene::Targets targets(gpu);
        targets.SetIntzSupported(true);
        targets.BeginFrame(1920, 1080, 1);
        Check(gpu.Live() == 2, "targets exist before the loss");

        targets.DeviceLost();
        Check(gpu.Live() == 0 && targets.GetStatus() == scene::Status::Lost && !targets.Ready(), "a lost device leaves nothing alive");
        const int made = gpu.depthCalls;
        Check(!targets.BeginFrame(1920, 1080, 1) && gpu.depthCalls == made, "nothing is made while the device is lost");
        targets.DeviceLost();
        Check(gpu.Live() == 0 && targets.GetStatus() == scene::Status::Lost, "losing it twice is harmless");

        targets.DeviceReset();
        Check(targets.GetStatus() == scene::Status::Waiting && gpu.Live() == 0, "after the reset the targets wait for the next world pass");
        Check(targets.BeginFrame(1280, 720, 1) && gpu.depthW == 1280 && gpu.normalH == 720, "the next world pass makes them for the new size");
        Check(targets.Generation() == 2 && gpu.leaks == 0, "they are a new generation, with nothing leaked");

        // A reset that brings the same size still makes them again: the old ones were released with the loss.
        targets.DeviceLost();
        targets.DeviceReset();
        Check(targets.BeginFrame(1280, 720, 1) && gpu.Live() == 2 && targets.Generation() == 3, "the same size after a reset is made again");

        // Reset without a loss event first (a core that only raises the reset): still safe.
        FakeGpu       gpu2;
        scene::Targets targets2(gpu2);
        targets2.SetIntzSupported(true);
        targets2.DeviceReset();
        Check(targets2.BeginFrame(800, 600, 1) && gpu2.Live() == 2, "a reset with no loss before it leaves the targets usable");

        // A loss before the first world pass.
        FakeGpu       gpu3;
        scene::Targets targets3(gpu3);
        targets3.SetIntzSupported(true);
        targets3.DeviceLost();
        targets3.DeviceReset();
        Check(gpu3.Live() == 0 && targets3.BeginFrame(800, 600, 1) && gpu3.Live() == 2, "a loss before any world pass is harmless");
    }

    void TestMultisample()
    {
        FakeGpu       gpu;
        scene::Targets targets(gpu);
        targets.SetIntzSupported(true);
        targets.BeginFrame(1920, 1080, 1);
        Check(!targets.BeginFrame(1920, 1080, 8) && targets.GetStatus() == scene::Status::Multisampled, "a multisampled colour target refuses the depth");
        Check(gpu.Live() == 0, "and releases what existed");
        const int made = gpu.depthCalls;
        for (int i = 0; i < 10; ++i) targets.BeginFrame(1920, 1080, 8);
        Check(gpu.depthCalls == made, "it does not try to make a depth for it again");
        Check(targets.BeginFrame(1920, 1080, 1) && targets.Ready() && gpu.Live() == 2, "multisampling gone (a reset), the targets come back");
        Check(!targets.BeginFrame(1920, 1080, 2) && targets.GetStatus() == scene::Status::Multisampled, "2x is refused too");
        Check(targets.BeginFrame(1920, 1080, 0) && targets.Ready(), "a multisample type of 0 (none) is accepted");
    }

    void TestMultisampledOptIn()
    {
        FakeGpu       gpu;
        scene::Targets targets(gpu);
        targets.SetIntzSupported(true);
        scene::Config config;
        config.multisampled = true;
        targets.Configure(config);
        Check(targets.BeginFrame(1920, 1080, 8) && targets.Ready() && gpu.Live() == 2, "with the opt-in a multisampled colour target gets its targets");
        config.multisampled = false;
        targets.Configure(config);
        Check(gpu.Live() == 0, "taking the opt-in away releases them");
        Check(!targets.BeginFrame(1920, 1080, 8) && targets.GetStatus() == scene::Status::Multisampled, "and the refusal is back");
    }

    void TestFailure()
    {
        FakeGpu       gpu;
        scene::Targets targets(gpu);
        targets.SetIntzSupported(true);
        gpu.failDepth = true;
        for (int i = 0; i < 10; ++i) targets.BeginFrame(1920, 1080, 1);
        Check(targets.GetStatus() == scene::Status::Failed && gpu.Live() == 0, "a refused depth leaves the status Failed and nothing alive");
        Check(gpu.depthCalls == 3, "a failing size is tried three times, not every frame");

        gpu.failDepth = false;
        Check(targets.BeginFrame(1920, 1080, 1) == false && gpu.depthCalls == 3, "still left alone at the same size");
        Check(targets.BeginFrame(1600, 900, 1) && targets.Ready(), "a new size is tried at once");

        FakeGpu       other;
        scene::Targets second(other);
        second.SetIntzSupported(true);
        other.failDepth = true;
        for (int i = 0; i < 5; ++i) second.BeginFrame(1024, 768, 1);
        other.failDepth = false;
        second.DeviceLost();
        second.DeviceReset();
        Check(second.BeginFrame(1024, 768, 1) && second.Ready(), "a device reset lets a failed size be tried again");

        FakeGpu       third;
        scene::Targets withNormals(third);
        withNormals.SetIntzSupported(true);
        third.failNormals = true;
        withNormals.BeginFrame(640, 480, 1);
        Check(withNormals.GetStatus() == scene::Status::Failed && third.Live() == 0, "normals refused after the depth was made: the depth is released too");
    }

    void TestOff()
    {
        FakeGpu       gpu;
        scene::Targets targets(gpu);
        targets.SetIntzSupported(true);
        targets.BeginFrame(1920, 1080, 1);
        scene::Config off;
        off.enabled = false;
        targets.Configure(off);
        Check(gpu.Live() == 0 && targets.GetStatus() == scene::Status::Off, "switching it off releases the targets");
        Check(!targets.BeginFrame(1920, 1080, 1) && gpu.Live() == 0, "a world pass makes nothing while it is off");
        targets.DeviceLost();
        targets.DeviceReset();
        Check(targets.GetStatus() == scene::Status::Off, "a loss and a reset do not wake it");
        targets.Configure(scene::Config{});
        Check(targets.BeginFrame(1920, 1080, 1) && gpu.Live() == 2, "switched on again, the next world pass makes them");
        Check(std::string_view(scene::StatusName(scene::Status::Multisampled)).size() > 0, "every status has a name");
    }
}

int main()
{
    TestMake();
    TestDivisor();
    TestLostAndReset();
    TestMultisample();
    TestMultisampledOptIn();
    TestFailure();
    TestOff();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
