// SPDX-License-Identifier: GPL-3.0-or-later
// Where a light record comes from: the records the retail join added after the client's own, the maps they light, which
// sets are read from the retail tables, and the log line that tells it.

#include "Check.hpp"

#include "light/LightOrigin.hpp"

#include <cstdint>
#include <string>

namespace
{
    using check::Check;
    using namespace scene::light;

    LightRec Light(int32_t id, int32_t map)
    {
        LightRec r{};
        r.m_id = id;
        r.m_continentID = map;
        return r;
    }

    void Added()
    {
        // The client's own two records, then three the join added, on two maps.
        const LightRec records[5] = {Light(1, 0), Light(2, 1), Light(10, 2706), Light(11, 2706), Light(12, 2800)};
        Joined<LightRec> lights;
        lights.records = records;
        lights.own = 2;
        lights.count = 5;
        Check(!lights.Added(&records[0]) && !lights.Added(&records[1]), "the client's own records are not added");
        Check(lights.Added(&records[2]) && lights.Added(&records[4]), "the records after them are added");
        Check(!lights.Added(nullptr) && !lights.Added(&records[4] + 1), "no record, and a record past the table, are not added");
        const std::vector<int32_t> maps = RetailMaps(lights);
        Check(maps.size() == 2 && maps[0] == 2706 && maps[1] == 2800, "the maps of the added records, sorted, each once");

        lights.own = 5;
        Check(!lights.Added(&records[4]) && RetailMaps(lights).empty(), "nothing joined: nothing is added, no retail map");
        Joined<LightRec> none;
        Check(!none.Added(&records[0]) && RetailMaps(none).empty(), "no table: nothing is added");
    }

    void Sets()
    {
        Check(RetailSet(true, false) && RetailSet(false, true) && RetailSet(true, true) && !RetailSet(false, false),
              "a set is read from the retail tables when its row is retail or its map is lit by retail rows");
    }

    void Line()
    {
        LightRec global = Light(7, 2706);
        global.m_lightParamsID[0] = 6412;
        global.m_lightParamsID[4] = 3;
        const auto origin = [](uint32_t id) {
            SetOrigin o;
            o.added = id == 6412;
            o.retailBands = true;
            o.skyboxId = id == 6412 ? 440 : 0;
            return o;
        };
        const std::string line = DescribeLight(2706, global, true, origin);
        Check(line.find("map 2706, Light 7 (the map's global light) from the retail Light table") != std::string::npos &&
                  line.find("clear 6412: retail LightParams row, bands from the retail tables (wxl.light), skybox 440") != std::string::npos &&
                  line.find("; death 3: the client's LightParams row") != std::string::npos,
              "the line names the light's origin, each set's and its skybox");
        LightRec local = Light(8, 0);
        local.m_gameCoords[0] = 100.0f;
        local.m_gameFalloff[0] = 10.0f;
        local.m_gameFalloff[1] = 50.0f;
        const std::string own = DescribeLight(0, local, false, origin);
        Check(own.find("(100, 0, 0, 10 to 50 yd) from the client's Light.dbc: no set") != std::string::npos,
              "a positioned light tells its sphere; a light without a set says so");
    }
}

int main()
{
    Added();
    Sets();
    Line();
    return check::Finish();
}
