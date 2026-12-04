// SPDX-License-Identifier: GPL-3.0-or-later
// Which lights a draw or a box is offered, and which of them it keeps (see LightGrids.hpp).

#include "maplight/LightGrids.hpp"

#include <climits>

namespace scene::maplight
{
    int64_t Cell20(float v) { return static_cast<int64_t>(std::floor(static_cast<double>(v) * 0.05)); }

    float Score(const Offer& light, const Vec3& centre, float radius)
    {
        // The square inscribed in the sphere's horizontal disc: half a side r / sqrt(2), kScoreSide points a side.
        const float half = std::max(radius, 0.0f) * 0.70710678f;
        float sum = 0.0f;
        for (int i = 0; i < kScoreSide; ++i)
            for (int j = 0; j < kScoreSide; ++j)
            {
                const float u = kScoreSide > 1 ? (2.0f * static_cast<float>(i) / static_cast<float>(kScoreSide - 1) - 1.0f) : 0.0f;
                const float v = kScoreSide > 1 ? (2.0f * static_cast<float>(j) / static_cast<float>(kScoreSide - 1) - 1.0f) : 0.0f;
                const float dx = light.position.x - (centre.x + half * u);
                const float dy = light.position.y - (centre.y + half * v);
                const float dz = light.position.z - centre.z;
                sum += Level(light.terms, std::sqrt(dx * dx + dy * dy + dz * dz));
            }
        return light.brightness * sum / static_cast<float>(kScoreSide * kScoreSide);
    }

    bool Reaches(const Vec3& position, float end, const Vec3& centre, float radius)
    {
        const float dx = position.x - centre.x, dy = position.y - centre.y, dz = position.z - centre.z;
        const float reach = std::max(end, 0.0f) + std::max(radius, 0.0f);
        return dx * dx + dy * dy + dz * dz < reach * reach;
    }

    bool ReachesBox(const Vec3& position, float end, const Box& box)
    {
        const float dx = std::max({box.b.x - position.x, 0.0f, position.x - box.t.x});
        const float dy = std::max({box.b.y - position.y, 0.0f, position.y - box.t.y});
        const float dz = std::max({box.b.z - position.z, 0.0f, position.z - box.t.z});
        return end > 0.0f && dx * dx + dy * dy + dz * dz < end * end;
    }

    void ReachGrid::Build(std::span<const Vec3> positions, std::span<const float> ends)
    {
        *this = ReachGrid{};
        if (positions.empty() || ends.size() != positions.size())
            return;
        struct Cells
        {
            int64_t x0, x1, y0, y1;
        };
        std::vector<Cells> boxes(positions.size());
        int64_t minX = INT64_MAX, maxX = INT64_MIN, minY = INT64_MAX, maxY = INT64_MIN;
        for (size_t i = 0; i < positions.size(); ++i)
        {
            const float e = std::isfinite(ends[i]) ? std::max(ends[i], 0.0f) : 0.0f;
            boxes[i] = {Cell20(positions[i].x - e), Cell20(positions[i].x + e), Cell20(positions[i].y - e), Cell20(positions[i].y + e)};
            minX = std::min(minX, boxes[i].x0), maxX = std::max(maxX, boxes[i].x1);
            minY = std::min(minY, boxes[i].y0), maxY = std::max(maxY, boxes[i].y1);
        }
        while ((Coarse(maxX) - Coarse(minX) + 1) > kGridMaxSide || (Coarse(maxY) - Coarse(minY) + 1) > kGridMaxSide)
            ++m_shift;
        m_x0 = Coarse(minX), m_y0 = Coarse(minY);
        m_w = Coarse(maxX) - m_x0 + 1, m_h = Coarse(maxY) - m_y0 + 1;
        const size_t cells = static_cast<size_t>(m_w * m_h);
        m_start.assign(cells + 1, 0);
        const auto each = [&](size_t i, auto&& fn) {
            for (int64_t y = Coarse(boxes[i].y0); y <= Coarse(boxes[i].y1); ++y)
                for (int64_t x = Coarse(boxes[i].x0); x <= Coarse(boxes[i].x1); ++x)
                    fn(static_cast<size_t>((y - m_y0) * m_w + (x - m_x0)));
        };
        for (size_t i = 0; i < positions.size(); ++i)
            each(i, [&](size_t c) { ++m_start[c + 1]; });
        for (size_t c = 0; c < cells; ++c)
            m_start[c + 1] += m_start[c];
        m_items.resize(m_start[cells]);
        std::vector<uint32_t> fill(m_start.begin(), m_start.end() - 1);
        for (size_t i = 0; i < positions.size(); ++i)
            each(i, [&](size_t c) { m_items[fill[c]++] = static_cast<uint32_t>(i); });
        m_seen.assign(positions.size(), 0u);
        m_query = 0;
    }

    uint32_t KeepBest(std::span<Pick> picks, uint32_t keep)
    {
        const uint32_t n = static_cast<uint32_t>(std::min<size_t>(keep, picks.size()));
        // A stable sort: ties keep the order offered.
        std::stable_sort(picks.begin(), picks.end(), [](const Pick& a, const Pick& b) {
            if (a.score != b.score)
                return a.score > b.score;
            return a.distance2 < b.distance2;
        });
        return n;
    }
}
