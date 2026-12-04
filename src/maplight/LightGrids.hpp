// SPDX-License-Identifier: GPL-3.0-or-later
// Which lights a draw or a box is offered, and which of them it keeps. No client code: linked by the DLL and the tests.
//
// The client gives a draw the 4 lights nearest its sphere's centre among those linked in the 20-yard cells the sphere covers,
// and the terrain only the first 3. A chunk, a map object group or a model is lit per vertex by its own set: where two
// draws meet, a light kept by one and not the other ends in a straight line along their edge. On a map with 7680 chunks, 337
// of the 768 lit chunks are reached by more than 3 lights, and 887 of the 3728 (light, chunk) pairs within attenuationEnd are
// outside the cells the client reads.
//
// The choice here: every light whose reach (attenuationEnd) touches the sphere is offered, each scored by its mean level over
// kScoreSide x kScoreSide points of the square inscribed in the sphere's horizontal disc at its centre's height, times its
// brightness; the best first. Assumed: the points (the draw's surface and normals are not known here: no N.L), the reach cut
// at attenuationEnd.

#pragma once

#include "maplight/LightMath.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace scene::maplight
{
    /// The side of the grid of points a light is scored on. Assumed.
    inline constexpr int kScoreSide = 3;

    /// A light offered to a draw: where, its terms, its brightness (the mean of its colour's channels).
    struct Offer
    {
        Vec3 position{};
        Attenuation terms{};
        float brightness = 0.0f;
    };

    /// How much `light` gives the draw of sphere (centre, radius): brightness times its mean Level over the points.
    float Score(const Offer& light, const Vec3& centre, float radius);

    /// Whether a light at `position` of reach `end` touches the sphere: |position - centre| - radius < end.
    bool Reaches(const Vec3& position, float end, const Vec3& centre, float radius);

    /// The squared distance between two points.
    inline float Distance2(const Vec3& a, const Vec3& b)
    {
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return dx * dx + dy * dy + dz * dz;
    }

    /// A box (b the least corner, t the greatest).
    struct Box
    {
        Vec3 b{}, t{};
    };

    /// Whether a light at `position` of reach `end` touches the box: its distance to the box under `end`. A terrain chunk's
    /// ground box is its heights, not the client's sphere, whose top is raised to its doodads' tops (the sphere of a chunk
    /// under a tall building reaches hundreds of lights in the air).
    bool ReachesBox(const Vec3& position, float end, const Box& box);

    /// The 20-yard cell of a coordinate (not wrapped).
    int64_t Cell20(float v);

    /// The map's lights by every 20-yard cell their reach (attenuationEnd, a square on x and y) covers, coarser cells (20 * 2^k
    /// yards) when the reaches span more than kGridMaxSide cells: a draw is offered every light whose reach may touch its
    /// sphere, each once.
    inline constexpr int kGridMaxSide = 1024;

    class ReachGrid
    {
    public:
        void Build(std::span<const Vec3> positions, std::span<const float> ends);
        bool Empty() const { return m_items.empty(); }
        /// The cells are 20 * 2^Shift() yards a side.
        uint32_t Shift() const { return m_shift; }

        /// fn(index) once for each light in the cells the sphere's square (centre +- radius on x and y) covers.
        template <class Fn>
        void Query(const Vec3& centre, float radius, Fn&& fn) const
        {
            if (m_items.empty() || !(radius >= 0.0f) || !std::isfinite(centre.x) || !std::isfinite(centre.y) || !std::isfinite(radius))
                return;
            const int64_t x0 = std::max<int64_t>(Coarse(Cell20(centre.x - radius)), m_x0);
            const int64_t x1 = std::min<int64_t>(Coarse(Cell20(centre.x + radius)), m_x0 + m_w - 1);
            const int64_t y0 = std::max<int64_t>(Coarse(Cell20(centre.y - radius)), m_y0);
            const int64_t y1 = std::min<int64_t>(Coarse(Cell20(centre.y + radius)), m_y0 + m_h - 1);
            if (x1 < x0 || y1 < y0)
                return;
            if (++m_query == 0)
            {
                std::fill(m_seen.begin(), m_seen.end(), 0u);
                m_query = 1;
            }
            for (int64_t y = y0; y <= y1; ++y)
                for (int64_t x = x0; x <= x1; ++x)
                {
                    const size_t cell = static_cast<size_t>((y - m_y0) * m_w + (x - m_x0));
                    for (uint32_t k = m_start[cell]; k < m_start[cell + 1]; ++k)
                    {
                        const uint32_t i = m_items[k];
                        if (m_seen[i] == m_query)
                            continue;
                        m_seen[i] = m_query;
                        fn(i);
                    }
                }
        }

    private:
        int64_t Coarse(int64_t cell20) const
        {
            return cell20 >= 0 ? cell20 >> m_shift : -((-cell20 + (int64_t(1) << m_shift) - 1) >> m_shift);
        }

        uint32_t m_shift = 0;
        int64_t m_x0 = 0, m_y0 = 0, m_w = 0, m_h = 0;
        std::vector<uint32_t> m_start; ///< m_w * m_h + 1
        std::vector<uint32_t> m_items;
        mutable std::vector<uint32_t> m_seen; ///< per light: the last query that gave it
        mutable uint32_t m_query = 0;
    };

    /// A light a draw may keep, with its score and its squared distance to the draw's centre.
    struct Pick
    {
        const void* light = nullptr;
        float score = 0.0f;
        float distance2 = 0.0f;
    };

    /// The `keep` best of `picks` (highest score first; ties: nearest the centre, then the order offered) moved to its front,
    /// in that order; the count kept.
    uint32_t KeepBest(std::span<Pick> picks, uint32_t keep);

    /// A selection of the client's is ours to add to only for the world's scene: a model frame's scene, the character
    /// screen's or any other, is the client's alone.
    inline bool ForWorld(const void* scene, const void* world) { return scene && scene == world; }
}
