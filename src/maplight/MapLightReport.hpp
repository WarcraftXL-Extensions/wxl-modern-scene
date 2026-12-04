// SPDX-License-Identifier: GPL-3.0-or-later
// The lines the map lights tell the log: the map made, the map left, and once a minute the draws, the cost and the service.

#pragma once

#include "maplight/State.hpp"

namespace scene::maplight::report
{
    /// The lights made for a map (or none, or a file cut short); `path` is the file's name.
    void MapMade(const MapInfo& info, const char* path, bool fileOk, bool flicker);

    /// The map is left or another one loaded: what the draws did on it, once (nothing when none was counted).
    void MapLeft(State& state);

    /// The settings changed (or were first read).
    void Configured(const Options& before, const Options& now, bool first);

    /// The minute's lines (see State::TakeMinute); `microsPerTick` converts the counter the cost is read in.
    void MinuteLines(const Minute& minute, const State& state, double microsPerTick);
}
