// SPDX-License-Identifier: GPL-3.0-or-later
// The retail lighting state written as the client's CurrentLight (no client code: the tests link it).

#include "light/LightBands.hpp"

#include <algorithm>
#include <cmath>

namespace scene::light
{
    namespace
    {
        uint8_t Byte(float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

        Color Pack(uint8_t r, uint8_t g, uint8_t b)
        {
            Color c;
            c.b = b;
            c.g = g;
            c.r = r;
            c.a = 0xFF;
            return c;
        }

        Color Pack(const WXL_LightRgb& c) { return Pack(Byte(c.r), Byte(c.g), Byte(c.b)); }

        bool Black(const Color& c) { return !c.r && !c.g && !c.b; }

        Color Scaled(const Color& c, float k)
        {
            return Pack(Byte(c.r * k / 255.0f), Byte(c.g * k / 255.0f), Byte(c.b * k / 255.0f));
        }

        /// The colour at full brightness: its hue and saturation with the strongest channel at 255.
        Color Peak(const Color& c)
        {
            const uint8_t top = std::max({c.r, c.g, c.b});
            return top ? Scaled(c, 255.0f / top) : c;
        }
    }

    float FogEndYards(const WXL_LightState& s)
    {
        if (s.fogEnd > 0.0f)
            return s.fogEnd;
        if (s.mainFogEndDist > 0.0f)
            return s.mainFogEndDist;
        const float yards = s.fogDensity > 0.0f ? 1000.0f / s.fogDensity : 1500.0f;
        return std::min(1500.0f, std::max(40.0f, yards));
    }

    float FogStartFraction(const WXL_LightState& s)
    {
        return s.fogScaler > 0.0f && s.fogScaler < 0.999f ? s.fogScaler : 0.2f;
    }

    bool FillBands(const WXL_LightState& s, const LightParamsRec& params, CurrentLight& out, const ClientFog& clientFog,
                   bool keepBlack)
    {
        if (!s.valid)
            return false;
        const Color diffuse = Pack(s.direct);
        const Color ambient = Pack(s.ambient);
        if (Black(diffuse) && Black(ambient) && !keepBlack)
            return false;

        out.m_diffuse = diffuse;
        out.m_ambient = ambient;

        // Sky: retail leaves the dome's colours at 0 where a skybox or the fog is meant to show; the client's dome then
        // takes the fog's colour, so the horizon meets the fog without a seam (the ambient when the fog is black).
        // The fog colour: the sky fog colour; calibrated, mixed toward EndFogColor (FogModel.hpp).
        const FogBands fogBands = clientFog.calibrated ? CalibratedFog(s, clientFog) : FogBands{};
        const Color fog = Pack(clientFog.calibrated ? FogColourAt(s, fogBands, clientFog) : s.skyFog);
        const Color skyFallback = Black(fog) ? ambient : fog;
        const WXL_LightRgb* sky[5] = {&s.skyTop, &s.skyMiddle, &s.skyBand1, &s.skyBand2, &s.skySmog};
        for (int i = 0; i < 5; ++i)
        {
            out.m_skyColors[i] = Pack(*sky[i]);
            if (Black(out.m_skyColors[i]))
                out.m_skyColors[i] = skyFallback;
        }
        out.m_skyColors[5] = fog;

        // Shadows: the client reads the red channel as the shadows' opacity. Retail's 0 is "none stored", not "no shadow".
        const uint8_t shadow = Byte(s.shadowOpacity);
        const uint8_t opacity = shadow ? shadow : kDefaultShadowOpacity;
        out.m_shadowOpacity = Pack(opacity, opacity, opacity);

        // Sun and clouds: retail leaves them at 0 (its sun is the skybox's). The sun's colour is the light it casts at full
        // brightness; the lit side of a cloud the light itself. The cloud shades keep their values (0 is common in the
        // client's own tables).
        const Color sun = Pack(s.sunColor);
        out.m_sunCloudColors[0] = Black(sun) ? Peak(diffuse) : sun;
        const Color cloudSun = Pack(s.cloudSunColor);
        out.m_sunCloudColors[1] = Black(cloudSun) ? diffuse : cloudSun;
        out.m_sunCloudColors[2] = Pack(s.cloudEmissive);
        out.m_sunCloudColors[3] = Pack(s.cloudLayer1Ambient);
        out.m_sunCloudColors[4] = Pack(s.cloudLayer2Ambient);

        // Water: an ocean or river colour at 0 would draw black water; the far colour then follows the fog, the near one
        // is darker.
        const WXL_LightRgb* water[4] = {&s.oceanClose, &s.oceanFar, &s.riverClose, &s.riverFar};
        for (int i = 0; i < 4; ++i)
        {
            out.m_waterColors[i] = Pack(*water[i]);
            if (Black(out.m_waterColors[i]))
                out.m_waterColors[i] = (i & 1) ? fog : Scaled(fog, 0.6f);
        }

        out.m_fogEnd = clientFog.calibrated ? fogBands.end : FogEndYards(s);
        out.m_fogStartMul = clientFog.calibrated ? fogBands.startMul : std::clamp(FogStartFraction(s), -1.0f, 1.0f);
        out.m_fogRate = 1.0f;
        out.m_floatBand2 = 1.0f;
        out.m_cloudDensity = s.cloudDensity;
        out.m_floatBand4 = 0.95f;
        out.m_floatBand5 = 1.0f;

        // The highlight is the record's integer, converted to a float as the client does.
        out.m_highlightSky = static_cast<float>(params.m_highlightSky);
        out.m_glow = s.glow;
        out.m_waterShallowAlpha = s.waterShallowAlpha;
        out.m_waterDeepAlpha = s.waterDeepAlpha;
        out.m_oceanShallowAlpha = s.oceanShallowAlpha;
        out.m_oceanDeepAlpha = s.oceanDeepAlpha;

        // The skybox and cloud ids are the record's: the client's table holds the retail skyboxes under their own ids.
        out.m_skyboxes[0].m_id = static_cast<uint32_t>(params.m_lightSkyboxID);
        out.m_skyboxes[0].m_weight = 1.0f;
        out.m_cloudTypeId = static_cast<uint32_t>(params.m_cloudTypeID);
        out.m_cloudWeight = 1.0f;
        return true;
    }

    bool BandsFor(const WXL_LightApi& api, int32_t time, const LightParamsRec& params, CurrentLight& out,
                  const ClientFog& fog, bool keepBlack)
    {
        if (!api.EvaluateParams)
            return false;
        WXL_LightState state;
        if (!api.EvaluateParams(static_cast<uint32_t>(params.m_id), static_cast<float>(time), &state))
            return false;
        return FillBands(state, params, out, fog, keepBlack);
    }
}
