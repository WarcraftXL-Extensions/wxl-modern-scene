// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.maplight table (see Table.hpp).

#include "maplight/Table.hpp"

#include "maplight/State.hpp"

namespace scene::maplight
{
    namespace
    {
        State& S() { return State::Instance(); }

        uint32_t __cdecl LightsInBox(const float box[6], const float camera[3], WXL_MapLightRows* out, uint32_t max, uint32_t* reached)
        {
            return S().LightsInBox(box, camera, out, max, reached);
        }
        float    __cdecl ColourScale() { return S().ColourScale(); }
        uint32_t __cdecl Generation() { return S().Generation(); }
        uint32_t __cdecl ColourStamp() { return S().ColourStamp(); }
        uint32_t __cdecl LightCount() { return S().LightCount(); }
        uint32_t __cdecl LightsInChunk(const float box[6], const float camera[3], WXL_MapLightRows* out, uint32_t max, uint32_t* reached)
        {
            return S().LightsInChunk(box, camera, out, max, reached);
        }
        uint32_t __cdecl LightsNear(const float centre[3], float radius, const float origin[3], WXL_MapLightRows* out, uint32_t max,
                                    uint32_t* reached)
        {
            return S().LightsNear(centre, radius, origin, out, max, reached);
        }
        uint32_t __cdecl SharedLights(WXL_MapLightRows* out, uint32_t max, uint32_t* frame) { return S().SharedLights(out, max, frame); }
        uint32_t __cdecl Lamps(const float box[6], WXL_MapLightLamp* out, uint32_t max, uint32_t* reached)
        {
            return S().Lamps(box, out, max, reached);
        }

        const WXL_MapLightApi g_table = {sizeof(WXL_MapLightApi), WXL_MAP_LIGHT_API_VERSION, &LightsInBox, &ColourScale, &Generation,
                                         &ColourStamp,            &LightCount,              &LightsInChunk, &LightsNear, &SharedLights,
                                         &Lamps};
    }

    const WXL_MapLightApi& Table() { return g_table; }
}
