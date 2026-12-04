// SPDX-License-Identifier: GPL-3.0-or-later
// DayNight::LoadLightingBands fed by the retail lighting tables: one LightParams set at a time of day, from the wxl.light
// service, written into the client's CurrentLight the way the client's own bands would be. No client code: the tests link it.

#pragma once

#include "light/CurrentLight.hpp"
#include "light/FogModel.hpp"

#include <wxl/abi/Light.h>
#include <wxl/offsets/LightParamsRec.hpp>

#include <cstdint>

namespace scene::light
{
    /// The client's LightParamsRec (LightParams.dbc, 9 fields), as LoadLightingBands reads it.
    using LightParamsRec = wxl::offsets::layout::LightParamsRec;

    /// What retail leaves at 0 and the 3.3.5 client does not read as 0, as the packed byte the client holds it: the
    /// client's usual shadow band is 0x4D4D4D.
    constexpr uint8_t kDefaultShadowOpacity = 0x4D;

    /// The client's fog distance in yards for a LightData row: FogEnd, else MainFogEndDist, else the distance 1000 / FogDensity
    /// stands for (40 to 1500).
    float FogEndYards(const WXL_LightState& s);
    /// The client's fog start fraction: FogScaler when in (0, 0.999), else 0.2.
    float FogStartFraction(const WXL_LightState& s);

    /// Writes every field LoadLightingBands writes, from a retail state and the set's record (the highlight, the skybox and
    /// the cloud type are the record's, as the client reads them). False (nothing written) for an invalid state, and for a
    /// state that lights nothing (every colour 0) unless `keepBlack`.
    /// `fog` calibrated: the fog by FogModel.hpp (the client's far clip and fog mode in it); else the first native light's.
    bool FillBands(const WXL_LightState& state, const LightParamsRec& params, CurrentLight& out, const ClientFog& fog = {},
                   bool keepBlack = false);

    /// The service's answer for the set `params` names (its id is retail's: the ids are 1:1) at `time` (half-minutes), as
    /// FillBands writes it. False: the tables lack it (or it lights nothing and not `keepBlack`), or the table has no
    /// EvaluateParams.
    bool BandsFor(const WXL_LightApi& api, int32_t time, const LightParamsRec& params, CurrentLight& out,
                  const ClientFog& fog = {}, bool keepBlack = false);
}
