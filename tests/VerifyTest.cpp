// SPDX-License-Identifier: GPL-3.0-or-later
// The verifier's bookkeeping on a stand-in for the device: which boxes are issued, how the answers are read back without
// waiting, what a miss hands back to its channel, and what happens to a query that never ends or to a lost device.

#include "Check.hpp"

#include "occlusion/Verify.hpp"

#include <cstdint>
#include <map>

using namespace scene::occlusion;
using check::Check;

int main()
{
    {
        struct Port : QueryPort
        {
            std::map<uint32_t, int> ready;   // handle -> frames left before done
            std::map<uint32_t, uint32_t> pixels;
            uint32_t next = 1, drawn = 0, dropped = 0, frame = 0;
            uint32_t seenKey = 0;
            uint32_t current = 0;
            bool Begin(uint32_t& h) override
            {
                h = next++;
                current = h;
                ready[h] = 2;
                return true;
            }
            void Draw(const float mn[3], const float[3]) override
            {
                ++drawn;
                pixels[current] = mn[0] == 99.0f ? 17u : 0u; // the box at x 99 is "seen"
            }
            void End(uint32_t) override {}
            int Read(uint32_t h, uint32_t& px) override
            {
                if (ready[h] < 0) return 0; // never done
                if (ready[h]-- > 0) return 0;
                px = pixels[h];
                return 1;
            }
            void Drop(uint32_t) override { ++dropped; }
        } port;

        Verifier v;
        v.NewFrame();
        const float seen[3] = { 99, 0, 0 }, hid[3] = { 1, 0, 0 }, top[3] = { 2, 1, 1 };
        for (uint32_t k = 1; k <= 10; ++k) v.Candidate(1, k, k == 7 ? seen : hid, top);
        v.Candidate(2, 0, hid, top); // no key: not checked
        Check(v.Candidates() == 10, "boxes without a key are not candidates");
        Check(v.Issue(port, 4, 1) == 4, "a frame issues its budget");
        v.NewFrame();
        for (uint32_t k = 1; k <= 10; ++k) v.Candidate(1, k, k == 7 ? seen : hid, top);
        v.Issue(port, 4, 2);
        v.NewFrame();
        for (uint32_t k = 1; k <= 10; ++k) v.Candidate(1, k, k == 7 ? seen : hid, top);
        v.Issue(port, 4, 3);
        Check(port.drawn == 12, "three frames: twelve boxes drawn, every candidate in turn");
        for (uint32_t f = 3; f < 8; ++f) v.Poll(port, f);
        Check(v.InFlight() == 0, "every query read back, none waited for");
        Check(v.Channel(1).verified == 12, "twelve verified on the channel");
        Check(v.Channel(1).missed == 1 && v.WorstPixels() == 17, "the box that was seen is a miss, its pixels noted");
        uint32_t keys[8];
        Check(v.Take(1, keys, 8) == 1 && keys[0] == 7, "its key is handed back to its channel");
        Check(v.Take(1, keys, 8) == 0 && v.Take(2, keys, 8) == 0, "once, and to no other channel");

        // A query that never ends is given up after a while and handed back to the port.
        v.NewFrame();
        v.Candidate(3, 5, hid, top);
        v.Issue(port, 1, 100);
        port.ready[port.next - 1] = -1;
        v.Poll(port, 130);
        Check(v.InFlight() == 1, "a query not done is waited for (without blocking)");
        v.Poll(port, 200);
        Check(v.InFlight() == 0 && port.dropped == 1 && v.GivenUp() == 1, "after sixty frames it is given up and dropped");
        v.Lost();
        Check(v.InFlight() == 0 && v.Candidates() == 0, "a lost device forgets everything in flight");
    }

    return check::Finish();
}
