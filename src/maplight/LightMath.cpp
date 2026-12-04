// SPDX-License-Identifier: GPL-3.0-or-later
// The maths of a map light (see LightMath.hpp).

#include "maplight/LightMath.hpp"

#include <algorithm>
#include <cmath>

namespace scene::maplight
{
    namespace
    {
        uint32_t Hash(uint32_t v)
        {
            v ^= v >> 16;
            v *= 0x7FEB352Du;
            v ^= v >> 15;
            v *= 0x846CA68Bu;
            v ^= v >> 16;
            return v;
        }

        /// A value in [0, 1] per whole step `i` of light `seed`.
        float Noise(uint32_t seed, int64_t i)
        {
            return static_cast<float>(Hash(seed * 0x9E3779B9u ^ static_cast<uint32_t>(i) ^ static_cast<uint32_t>(i >> 32) * 0x85EBCA6Bu) >> 8) /
                   static_cast<float>(1u << 24);
        }
    }

    Attenuation Attenuate(float start, float end)
    {
        if (!(end > 0.0f) || !std::isfinite(end))
            end = 1.0f;
        if (!(start >= 0.0f) || !(start < end))
            start = 0.0f;
        const float q = (1.0f / kEndLevel - 1.0f) / (end * end - start * start);
        const float c = 1.0f - q * start * start;
        if (c >= kMinConstant)
            return {c, 0.0f, q};
        // A start past a quarter of the end, near it: the end kept, the start's level given up (under 1 there).
        return {kMinConstant, 0.0f, (1.0f / kEndLevel - kMinConstant) / (end * end)};
    }

    Vec3 Colour(const Record& light, float scale)
    {
        const float k = light.intensity * scale / 255.0f;
        return {light.r * k, light.g * k, light.b * k};
    }

    Skip Rule(const Record& light, bool spots)
    {
        if (light.spot && !spots)
            return Skip::Spot;
        if (!std::isfinite(light.position.x) || !std::isfinite(light.position.y) || !std::isfinite(light.position.z))
            return Skip::Position;
        if (!(light.attenuationEnd > 0.0f) || !std::isfinite(light.attenuationEnd))
            return Skip::Range;
        if (!(light.intensity > 0.0f) || (light.r | light.g | light.b) == 0)
            return Skip::Dark;
        return Skip::None;
    }

    float Flicker(const Animation& animation, float seconds, uint32_t seed)
    {
        const float amplitude = std::clamp(animation.amplitude / 100.0f, 0.0f, 1.0f);
        const float rate = std::max(animation.frequency, 0.0f) / 10.0f;
        if (amplitude <= 0.0f || rate <= 0.0f || animation.function < 1 || animation.function > 3)
            return 1.0f;
        float wave = 0.0f; // 0 full, 1 dimmed by the whole amplitude
        const double t = static_cast<double>(seconds) * rate;
        if (animation.function == 1)
        {
            // Out of phase per light: the seed's own start.
            const double phase = (Hash(seed) & 0xFFFF) / 65536.0;
            wave = static_cast<float>(0.5 + 0.5 * std::sin(6.283185307179586 * (t + phase)));
        }
        else
        {
            const double whole = std::floor(t);
            const int64_t i = static_cast<int64_t>(whole);
            if (animation.function == 3)
                wave = Noise(seed, i);
            else
            {
                const float f = static_cast<float>(t - whole);
                const float s = f * f * (3.0f - 2.0f * f);
                wave = Noise(seed, i) + (Noise(seed, i + 1) - Noise(seed, i)) * s;
            }
        }
        return 1.0f - amplitude * wave;
    }

    float Daylight(float dayProgression)
    {
        const float height = -std::cos(6.2831853f * dayProgression);
        return std::clamp((height + 0.2f) / 0.4f, 0.0f, 1.0f);
    }

    float Scale(float dayProgression)
    {
        const float day = 1.0f + (kDayScale - 1.0f) * Daylight(dayProgression);
        return std::max(kIntensity, 0.0f) * std::clamp(day, 0.0f, 1.0f);
    }

    float Level(const Attenuation& a, float distance)
    {
        const float den = a.constant + a.linear * distance + a.quadratic * distance * distance;
        return den > 0.0f ? 1.0f / den : 0.0f;
    }

    Cone SpotCone(const Record& light)
    {
        const float cx = std::cos(light.rotation.x), sx = std::sin(light.rotation.x);
        const float cy = std::cos(light.rotation.y), sy = std::sin(light.rotation.y);
        const float cz = std::cos(light.rotation.z), sz = std::sin(light.rotation.z);
        // +Z through Rx, then Ry, then Rz.
        const Vec3 a{0.0f, -sx, cx};
        const Vec3 b{sy * a.z, a.y, cy * a.z};
        Cone c;
        c.direction = {cz * b.x - sz * b.y, sz * b.x + cz * b.y, b.z};
        const float outer = std::clamp(std::isfinite(light.outerAngle) ? light.outerAngle : 0.0f, 0.0f, 6.2831853f);
        const float inner = std::clamp(std::isfinite(light.innerAngle) ? light.innerAngle : 0.0f, 0.0f, outer);
        c.cosOuter = std::cos(outer * 0.5f);
        c.cosInner = std::max(std::cos(inner * 0.5f), c.cosOuter + 1e-3f);
        return c;
    }

    float ConeFactor(const Cone& cone, const Vec3& toPoint)
    {
        const float len = std::sqrt(toPoint.x * toPoint.x + toPoint.y * toPoint.y + toPoint.z * toPoint.z);
        if (!(len > 0.0f))
            return 1.0f;
        const float cosAngle = (toPoint.x * cone.direction.x + toPoint.y * cone.direction.y + toPoint.z * cone.direction.z) / len;
        const float x = std::clamp((cosAngle - cone.cosOuter) / (cone.cosInner - cone.cosOuter), 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    WXL_MapLightRows MakeRows(const Vec3& position, const Vec3& origin, float end, const Vec3& colour, const Attenuation& terms,
                              const Cone* cone)
    {
        WXL_MapLightRows r{};
        r.position[0] = position.x - origin.x;
        r.position[1] = position.y - origin.y;
        r.position[2] = position.z - origin.z;
        r.endWindow = end > 0.0f && std::isfinite(end) ? 4.0f / end : 0.0f;
        r.colour[0] = colour.x, r.colour[1] = colour.y, r.colour[2] = colour.z;
        r.cosInner = cone ? cone->cosInner : 0.0f;
        r.constant = terms.constant, r.linear = terms.linear, r.quadratic = terms.quadratic;
        if (cone)
        {
            r.direction[0] = cone->direction.x, r.direction[1] = cone->direction.y, r.direction[2] = cone->direction.z;
            r.cosOuter = cone->cosOuter;
        }
        return r;
    }
}
