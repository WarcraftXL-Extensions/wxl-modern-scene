// SPDX-License-Identifier: GPL-3.0-or-later
// The retail fog of a LightData row written in the 3.3.5 client's fog terms. No client code: the tests link it.
//
// What the client does with fog (the decompiled DayNight code, checked against the 12340 image):
//   LoadLightingBands: m_fogEnd = float band 0 (yards), m_fogStartMul = float band 1 held to [-1, 1].
//   CalcColors: m_fogEnd held to 10 at least; in fog mode 1 (set by DayNight::Update for maps from 530 on when the device
//     caps allow) and m_fogEnd >= 27.777779: m_fogRate = CalcFogRate(start * end, end) and m_fogEnd = the far clip; then a
//     negative m_fogStartMul becomes 0.
//   CalcFogRate: range = min(farClip, 700) - 200; distance = end - start;
//     rate = distance <= range ? (1 - distance / range) * 5.5 + 1.5 : 1.5.
//   UpdateFog: end = min(farClip, m_fogEnd); start = end * m_fogStartMul; density = m_fogRate; colour = sky colour 5.
//   The terrain's vertex program draws fog = min(pow(max((end - d) / (end - start), 0), rate), 1): a linear ramp raised to
//   the rate. It is the only fog curve the client draws.
//
// What the retail client draws (read from its pixel shaders): for each fog record f, s = max(d - f.start, 0); the main
// exponential Tm = exp(-s * f.density); the height exponential Th the same with the height density; T = lerp(Tm, Th, ht)
// with ht the height-plane factor; T = min(T, sat((1 - d / f.end) * 1.428571)) (the end ramp, 0 at d = f.end, starting at
// 0.3 f.end); the end fog colour then follows: lerp(near colour, end colour, t^3). Which LightData column feeds which
// register is a reading, not a fact: the CPU side that fills the registers is not available.
//
// Two approximations are made here, each marked GUESS where no source gives the number:
//   RetailTransmittance: the retail curve for a horizontal view (ht = 0, no height fog, which a depth pass would add);
//   CalibratedFog: the client's ramp (start fraction, rate) nearest to it (least squares over the far clip).
// Both are in this file so that a formula known better replaces them alone.

#pragma once

#include <wxl/abi/Light.h>

namespace scene::light
{
    /// The end ramp's slope: 1 / (1 - 0.3), the constant the retail pixel shaders multiply the ramp by.
    inline constexpr float kEndRampSlope = 1.428571f;
    /// GUESS: the unit of FogDensity. The shader takes the exponent per yard from the register with no scale of its own, so
    /// the CPU hands it density x some unit; no source gives the unit. 0.001 reads "1000 / FogDensity yards" as the distance
    /// of one e-fold. To change when the CPU side is known. The fog state (src/fog) reads the same unit.
    inline constexpr float kDensityUnit = 0.001f;

    /// What the running client says about its fog.
    struct ClientFog
    {
        bool calibrated = false;  // off: the fog of the first native light (FogEnd, else 1000 / FogDensity; start 0.2)
        float farClip = 1000.0f;  // g_dnInfo.m_farClip
        int mode = 1;             // s_fogMode
    };

    /// CalcFogRate: the density a start and an end make.
    float ClientFogRate(float startMul, float end, float farClip);

    /// The retail fog's share of the scene left at distance `d` yards for a horizontal view (see above).
    float RetailTransmittance(const WXL_LightState& s, float d);

    /// The band values the fog calls for: what LoadLightingBands is to write as m_fogEnd and m_fogStartMul.
    struct FogBands
    {
        float end = 0.0f;       // m_fogEnd before CalcColors
        float startMul = 0.0f;  // m_fogStartMul before CalcColors
        float rate = 1.0f;      // the m_fogRate that CalcColors then makes (mode 1), for the log and the tests
        float error = 0.0f;     // root mean square gap between the client's ramp and the retail curve (0 to 1)
        bool guessed = false;   // some number is a GUESS
    };

    /// The client's ramp nearest the retail curve of `s`, as band values. Results are cached by their inputs.
    FogBands CalibratedFog(const WXL_LightState& s, const ClientFog& client);

    /// The fog's colour: the colour the retail fog gives, weighted by how much fog lies at each distance.
    WXL_LightRgb FogColourAt(const WXL_LightState& s, const FogBands& bands, const ClientFog& client);
}
