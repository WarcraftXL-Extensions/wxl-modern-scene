// SPDX-License-Identifier: GPL-3.0-or-later
// Where the client's light records come from (no client code: the tests link it).

#include "light/LightOrigin.hpp"

#include <algorithm>
#include <cstdio>

namespace scene::light
{
    namespace
    {
        const char* SlotName(int slot)
        {
            static const char* const kNames[8] = {"clear", "underwater", "storm", "storm underwater", "death", "slot 5", "slot 6", "slot 7"};
            return kNames[slot & 7];
        }
    }

    std::vector<int32_t> RetailMaps(const Joined<LightRec>& lights)
    {
        std::vector<int32_t> maps;
        if (!lights.records)
            return maps;
        for (uint32_t i = lights.own; i < lights.count; ++i)
            maps.push_back(lights.records[i].m_continentID);
        std::sort(maps.begin(), maps.end());
        maps.erase(std::unique(maps.begin(), maps.end()), maps.end());
        return maps;
    }

    bool RetailSet(bool addedRecord, bool retailMap) { return addedRecord || retailMap; }

    std::string DescribeLight(int mapId, const LightRec& light, bool addedLight,
                              const std::function<SetOrigin(uint32_t paramsId)>& origin)
    {
        const char* from = addedLight ? "the retail Light table (wxl.light)" : "the client's Light.dbc";
        char head[192];
        const bool global = light.m_gameCoords[0] == 0.0f && light.m_gameCoords[1] == 0.0f && light.m_gameCoords[2] == 0.0f;
        if (global)
            std::snprintf(head, sizeof head, "light: map %d, Light %d (the map's global light) from %s:", mapId, light.m_id, from);
        else
            std::snprintf(head, sizeof head, "light: map %d, Light %d (%.0f, %.0f, %.0f, %.0f to %.0f yd) from %s:", mapId,
                          light.m_id, light.m_gameCoords[0], light.m_gameCoords[1], light.m_gameCoords[2],
                          light.m_gameFalloff[0], light.m_gameFalloff[1], from);
        std::string line = head;
        bool first = true;
        for (int slot = 0; slot < 8; ++slot)
        {
            const auto id = static_cast<uint32_t>(light.m_lightParamsID[slot]);
            if (!id)
                continue;
            const SetOrigin o = origin(id);
            char part[192];
            std::snprintf(part, sizeof part, "%s %s %u: %s, bands from %s", first ? "" : ";", SlotName(slot), id,
                          o.added ? "retail LightParams row" : "the client's LightParams row",
                          o.retailBands ? "the retail tables (wxl.light)" : "the client's LightIntBand/LightFloatBand");
            line += part;
            if (o.skyboxId)
            {
                std::snprintf(part, sizeof part, ", skybox %u", o.skyboxId);
                line += part;
            }
            first = false;
        }
        if (first)
            line += " no set";
        return line;
    }
}
