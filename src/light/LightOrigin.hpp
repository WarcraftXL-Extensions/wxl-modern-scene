// SPDX-License-Identifier: GPL-3.0-or-later
// Where a Light record or a LightParams set of the client's tables comes from, and so where its bands are read. No client
// code: the tests link it.
//
// The wxl-db2 extension joins the retail rows to the client's tables after the client's TransformLights: its own records
// first, then the retail ones, in one block. The feed records how many records each table held before the join (its own),
// so a record past that count is a retail one.

#pragma once

#include <wxl/offsets/LightParamsRec.hpp>
#include <wxl/offsets/LightRec.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace scene::light
{
    using LightRec = wxl::offsets::layout::LightRec;

    /// One client table after the join: the block of its records, how many were the client's own, how many it holds.
    template <class Rec>
    struct Joined
    {
        const Rec* records = nullptr;
        uint32_t own = 0;
        uint32_t count = 0;

        /// Whether `rec` is a record the join added.
        bool Added(const void* rec) const
        {
            if (!records || count <= own || !rec)
                return false;
            const auto at = reinterpret_cast<uintptr_t>(rec);
            return at >= reinterpret_cast<uintptr_t>(records + own) && at < reinterpret_cast<uintptr_t>(records + count);
        }
    };

    /// The maps the added Light records light (retail maps), sorted, each once.
    std::vector<int32_t> RetailMaps(const Joined<LightRec>& lights);

    /// Where a set's bands come from: a set the retail rows gave the client's table, or one of the client's own ids on a map
    /// lit by the retail rows (retail's 3 and 9, the death and underwater sets, the client's rows of the same ids), is
    /// sampled from the retail tables; any other set is the client's own (its LightIntBand and LightFloatBand).
    bool RetailSet(bool addedRecord, bool retailMap);

    /// One set of a light, for the log.
    struct SetOrigin
    {
        bool added = false;        // the set's LightParams row is a retail one
        bool retailBands = false;  // its bands are sampled from the retail tables
        uint32_t skyboxId = 0;
    };

    /// One line for a light of the map: where the Light row and each of its sets come from.
    std::string DescribeLight(int mapId, const LightRec& light, bool addedLight,
                              const std::function<SetOrigin(uint32_t paramsId)>& origin);
}
