// SPDX-License-Identifier: GPL-3.0-or-later
// Made-up map light files and small helpers shared by the map lights' tests.

#pragma once

#include "maplight/LightFile.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace maplighttest
{
    using namespace scene::maplight;

    inline bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps * std::max(1.0f, std::fabs(b)); }

    /// A repeatable stream of numbers in [lo, hi].
    class Random
    {
    public:
        explicit Random(uint32_t seed) : m_seed(seed) {}
        float operator()(float lo, float hi)
        {
            m_seed = m_seed * 1664525u + 1013904223u;
            return lo + (hi - lo) * static_cast<float>(m_seed >> 8) / static_cast<float>(1u << 24);
        }

    private:
        uint32_t m_seed;
    };

    /// A point light of colour (r, g, b) at (x, y, z) reaching `end` yards.
    inline Record Point(uint32_t id, float x, float y, float z, float start, float end, float intensity = 1.0f, uint8_t r = 255,
                        uint8_t g = 200, uint8_t b = 100)
    {
        Record l;
        l.id = id;
        l.r = r, l.g = g, l.b = b;
        l.position = {x, y, z};
        l.attenuationStart = start;
        l.attenuationEnd = end;
        l.intensity = intensity;
        return l;
    }

    /// A spot light shining down, a whole opening of 90 degrees (inner 45).
    inline Record Spot(uint32_t id, float x, float y, float z, float end)
    {
        Record l = Point(id, x, y, z, 1.0f, end);
        l.spot = true;
        l.rotation = {3.14159265f, 0.0f, 3.14159265f};
        l.innerAngle = 0.7853982f;
        l.outerAngle = 1.5707963f;
        return l;
    }

    /// A file holding these lights, read whole.
    inline File MakeFile(std::vector<Record> points, std::vector<Record> spots = {}, std::vector<Animation> animations = {})
    {
        File f;
        f.ok = true;
        f.version = 20;
        f.pointStride = 0x38;
        f.points = std::move(points);
        f.spots = std::move(spots);
        f.animations = std::move(animations);
        return f;
    }

    /// `count` lights along x, 50 yards apart from the origin, at 10 yards of height, each reaching 30 yards.
    inline File Line(uint32_t count)
    {
        std::vector<Record> points;
        for (uint32_t i = 0; i < count; ++i)
            points.push_back(Point(100 + i, 50.0f * static_cast<float>(i), 0.0f, 10.0f, 2.0f, 30.0f));
        return MakeFile(std::move(points));
    }
}
