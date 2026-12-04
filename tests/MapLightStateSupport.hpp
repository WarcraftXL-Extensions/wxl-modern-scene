// SPDX-License-Identifier: GPL-3.0-or-later
// The map lights' state and table as the service tests use them: the one state the table answers from, quiet settings, and a
// made-up map loaded and framed.

#pragma once

#include "MapLightTestSupport.hpp"

#include "maplight/State.hpp"
#include "maplight/Table.hpp"

namespace maplighttest
{
    inline State& S() { return State::Instance(); }
    inline const WXL_MapLightApi& T() { return Table(); }

    constexpr float kBox[6] = {20.0f, -5.0f, 0.0f, 80.0f, 5.0f, 20.0f};
    constexpr float kEye[3] = {1.0f, 2.0f, 3.0f};

    inline Options Quiet()
    {
        Options o;
        o.flicker = false;
        o.cost = true;
        return o;
    }

    inline void Settle(const File& file, const Options& options = Quiet(), const Vec3& camera = {0.0f, 0.0f, 10.0f})
    {
        S().Configure(options);
        S().Load("Test", &file);
        S().Frame(0.5f, 1.0, camera);
        S().TakeMinute();
    }
}
