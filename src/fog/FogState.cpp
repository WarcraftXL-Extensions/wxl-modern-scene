// SPDX-License-Identifier: GPL-3.0-or-later
// The fog of a frame made from a light state (see FogState.hpp).

#include "fog/FogState.hpp"

#include <cmath>

namespace scene::fog
{
    namespace
    {
        bool Finite(const FogRecord& record)
        {
            for (const auto& row : record.f)
                for (const float x : row)
                    if (!std::isfinite(x))
                        return false;
            return true;
        }
    }

    FogResult MakeFog(const WXL_LightState& state, const FogScene& env)
    {
        FogResult out;
        out.record = RecordOf(state, env, &out.notes);
        out.finite = Finite(out.record);
        if (!out.finite)
            return out;
        out.opaqueDistance = OpaqueDistance(out.record, kOpaqueLeft, env.farClip);
        if (!(out.opaqueDistance > 0.0f))
            return out;
        out.density = std::log(1.0f / kOpaqueLeft) / out.opaqueDistance;
        if (!std::isfinite(out.density) || !(out.density > 0.0f) || out.density > kRampMaxDensity)
        {
            out.rampRefused = true;
            return out;
        }
        out.rampRow[0] = -out.density / kRampOrder;
        out.rampRow[1] = 1.0f;
        out.rampRow[2] = kRampOrder;
        out.rampRow[3] = 0.0f;
        const float along[3] = {out.opaqueDistance, 0.0f, 0.0f};
        const FogSample sample = Evaluate(out.record, along);
        for (int i = 0; i < 3; ++i)
            out.colour[i] = sample.colour[i];
        out.rampValid = true;
        return out;
    }
}
