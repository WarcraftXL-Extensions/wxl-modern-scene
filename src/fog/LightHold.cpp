// SPDX-License-Identifier: GPL-3.0-or-later
// The light state at the camera, held (see LightHold.hpp).

#include "fog/LightHold.hpp"

namespace scene::fog
{
    LightHold::Source LightHold::Resolve(bool answered, int32_t mapId, bool hold, WXL_LightState& state)
    {
        if (answered && state.valid)
        {
            m_state = state;
            m_map = mapId;
            m_have = true;
            return Source::Current;
        }
        if (!hold || !m_have || m_map != mapId || !m_state.valid)
            return Source::None;
        state = m_state;
        return Source::Held;
    }
}
