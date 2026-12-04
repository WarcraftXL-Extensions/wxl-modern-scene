// SPDX-License-Identifier: GPL-3.0-or-later
// The client's own zone lights (polygons that light a district) fed with the retail ZoneLight polygons: the lights the
// polygons cover, as the client's DayNight::FindAndAddZoneLight would add them. No client code: the tests link it.

#pragma once

#include <wxl/abi/Light.h>

#include <cstdint>
#include <string>

namespace scene::light
{
    /// How far outside its polygon a zone light reaches, in yards (the client's: its path boxes and distances are shifted by 50).
    constexpr float kZoneMargin = 50.0f;
    /// The client keeps at most this many near lights (DNInfo::AddZoneLight).
    constexpr uint32_t kMaxZoneLights = 5;

    /// What DNInfo::AddZoneLight takes: the Light row and its blend (the client's "distance %": 50 + yards inside, so 50 on the
    /// edge, 0 fifty yards outside, 100 fifty yards inside; BlendZoneLight weighs it blend / 100, at most 1).
    struct ZoneBlend
    {
        uint32_t zoneId = 0;
        uint32_t lightId = 0;
        uint32_t paramsId = 0;
        float depth = 0.0f; // yards inside the polygon's edge; negative outside
        float blend = 0.0f;
    };

    /// The weight BlendZoneLight gives a blend.
    float BlendWeight(float blend);

    /// The zone lights of `mapId` over `pos` (x, y, z of the client's world), in file order, as AddZoneLight is told them;
    /// 0 when the service answers none or has no ZoneLight tables.
    uint32_t ZoneBlends(const WXL_LightApi& api, int mapId, const float pos[3], ZoneBlend (&out)[kMaxZoneLights]);

    /// At most one line a second, and only for a different key.
    class LogGate
    {
    public:
        bool Allow(uint64_t key, uint64_t nowMs)
        {
            if (m_any && key == m_key) return false;
            if (m_any && nowMs - m_last < 1000) return false;
            m_any = true;
            m_key = key;
            m_last = nowMs;
            return true;
        }

    private:
        bool m_any = false;
        uint64_t m_key = 0, m_last = 0;
    };

    /// The line told when the active set changes: "light: active set 6464 (Light 13507, zone 2601) weight 100% [+ ...]".
    std::string DescribeActive(const ZoneBlend* blends, uint32_t count, uint32_t globalParamsId);

    /// What the line's change is keyed on: the sets of the zone lights over the place, and the global one.
    uint64_t ActiveKey(const ZoneBlend* blends, uint32_t count, uint32_t globalParamsId);
}
