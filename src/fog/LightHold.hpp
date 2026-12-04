// SPDX-License-Identifier: GPL-3.0-or-later
// The light state at the camera, held: where wxl.light has none (outside every Light of a map without a global one) the
// last state the map had at the camera stands in, instead of no fog at all. No client code: the tests link it.

#pragma once

#include <wxl/abi/Light.h>

#include <cstdint>

namespace scene::fog
{
    class LightHold
    {
    public:
        enum class Source
        {
            Current,  ///< the service's state, kept as the one to hold
            Held,     ///< the service had none: the last one of this map stands in
            None,     ///< none at all
        };

        /// `state` holds the service's answer when `answered` (it is then kept for `mapId`); with no answer and `hold`, it
        /// is given the last state kept for the same map.
        Source Resolve(bool answered, int32_t mapId, bool hold, WXL_LightState& state);

        /// The state kept, whatever the map; null before any.
        const WXL_LightState* Kept() const { return m_have ? &m_state : nullptr; }

    private:
        WXL_LightState m_state{};
        int32_t m_map = -1;
        bool m_have = false;
    };
}
