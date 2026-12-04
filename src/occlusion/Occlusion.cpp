// SPDX-License-Identifier: GPL-3.0-or-later

#include "occlusion/Occlusion.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace scene::occlusion
{
    namespace
    {
        bool Finite(double v) { return std::isfinite(v); }

        struct Vec4
        {
            double x = 0, y = 0, z = 0, w = 1;
        };

        Vec4 Transform(const Mat4& m, double x, double y, double z)
        {
            const double* a = m.m;
            return { x * a[0] + y * a[4] + z * a[8] + a[12], x * a[1] + y * a[5] + z * a[9] + a[13],
                     x * a[2] + y * a[6] + z * a[10] + a[14], x * a[3] + y * a[7] + z * a[11] + a[15] };
        }

        /// The view-space point at normalised device (ndcX, ndcY) lying `z` yards along the view axis, for a perspective
        /// projection whose w is the view z.
        bool ViewPoint(const Mat4& p, double ndcX, double ndcY, double z, double out[3])
        {
            const double* m = p.m;
            // clip.x = x m0 + y m4 + z m8 + m12, clip.y = x m1 + y m5 + z m9 + m13, clip.w = z.
            const double a   = ndcX * z - z * m[8] - m[12];
            const double b   = ndcY * z - z * m[9] - m[13];
            const double det = m[0] * m[5] - m[4] * m[1];
            if (std::fabs(det) < 1e-12) return false;
            out[0] = (a * m[5] - b * m[4]) / det;
            out[1] = (b * m[0] - a * m[1]) / det;
            out[2] = z;
            return true;
        }

        /// The corners of a box, each projected: false when one reaches the near plane.
        struct Rect
        {
            double x0 = 0, y0 = 0, x1 = 0, y1 = 0, nearest = 0;
        };

        bool Project(const Camera& camera, const float mn[3], const float mx[3], double margin, Rect& out)
        {
            out.x0 = out.y0 = 1e300;
            out.x1 = out.y1 = -1e300;
            out.nearest     = 1e300;
            for (int c = 0; c < 8; ++c)
            {
                const double x = (c & 1) ? mx[0] : mn[0];
                const double y = (c & 2) ? mx[1] : mn[1];
                const double z = (c & 4) ? mx[2] : mn[2];
                const Vec4   v = Transform(camera.worldToClip, x, y, z);
                if (!(v.w > static_cast<double>(camera.nearZ) + margin)) return false;
                const double nx = v.x / v.w, ny = v.y / v.w;
                out.x0      = std::min(out.x0, nx);
                out.x1      = std::max(out.x1, nx);
                out.y0      = std::min(out.y0, ny);
                out.y1      = std::max(out.y1, ny);
                out.nearest = std::min(out.nearest, v.w);
            }
            return true;
        }

        /// The texel columns (or rows) that the span [a, b] of normalised device coordinates touches: `pixels` across
        /// the viewport, `block` of them a texel, `count` texels; `down` for rows (texel 0 at the top, ndc +1).
        void Span(double a, double b, uint32_t pixels, uint32_t block, uint32_t count, bool down, int32_t& first, int32_t& last)
        {
            const double n = static_cast<double>(pixels) / static_cast<double>(block);
            double       u0, u1;
            if (down)
                u0 = (1.0 - b) * 0.5 * n, u1 = (1.0 - a) * 0.5 * n;
            else
                u0 = (a + 1.0) * 0.5 * n, u1 = (b + 1.0) * 0.5 * n;
            first = static_cast<int32_t>(std::floor(u0));
            last  = static_cast<int32_t>(std::floor(u1));
            first = std::clamp<int32_t>(first, 0, static_cast<int32_t>(count) - 1);
            last  = std::clamp<int32_t>(last, 0, static_cast<int32_t>(count) - 1);
        }
    }

    Mat4 Mat4::From(const float values[16])
    {
        Mat4 out;
        for (int i = 0; i < 16; ++i) out.m[i] = values[i];
        return out;
    }

    Mat4 Mat4::operator*(const Mat4& o) const
    {
        Mat4 out;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
            {
                double s = 0;
                for (int k = 0; k < 4; ++k) s += m[r * 4 + k] * o.m[k * 4 + c];
                out.m[r * 4 + c] = s;
            }
        return out;
    }

    bool Mat4::Inverse(Mat4& out) const
    {
        // Gauss-Jordan with partial pivoting, in doubles.
        double a[4][8];
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
            {
                a[r][c]     = m[r * 4 + c];
                a[r][c + 4] = r == c ? 1.0 : 0.0;
            }
        for (int c = 0; c < 4; ++c)
        {
            int pivot = c;
            for (int r = c + 1; r < 4; ++r)
                if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
            if (std::fabs(a[pivot][c]) < 1e-12) return false;
            if (pivot != c)
                for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[pivot][k]);
            const double inv = 1.0 / a[c][c];
            for (int k = 0; k < 8; ++k) a[c][k] *= inv;
            for (int r = 0; r < 4; ++r)
            {
                if (r == c) continue;
                const double f = a[r][c];
                if (f == 0.0) continue;
                for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
            }
        }
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) out.m[r * 4 + c] = a[r][c + 4];
        return true;
    }

    bool MakeCamera(const float worldToView[16], const float projection[16], Camera& out)
    {
        out = Camera{};
        if (!worldToView || !projection) return false;
        for (int i = 0; i < 16; ++i)
            if (!Finite(worldToView[i]) || !Finite(projection[i])) return false;
        const float* p = projection;
        // A perspective projection whose w is the view z: column 3 is (0, 0, 1, 0).
        if (std::fabs(p[3]) > 1e-6f || std::fabs(p[7]) > 1e-6f || std::fabs(p[11] - 1.0f) > 1e-3f || std::fabs(p[15]) > 1e-6f)
            return false;
        if (!(p[0] > 0.0f) || !(p[5] > 0.0f) || !(p[10] > 0.0f) || !(p[14] < 0.0f)) return false;
        // No skew (x does not depend on y): every client projection is so, and the reprojection counts on it.
        if (std::fabs(p[1]) > 1e-6f || std::fabs(p[4]) > 1e-6f || std::fabs(p[2]) > 1e-6f || std::fabs(p[6]) > 1e-6f) return false;
        out.worldToView = Mat4::From(worldToView);
        out.projection  = Mat4::From(projection);
        if (!out.worldToView.Inverse(out.viewToWorld)) return false;
        out.worldToClip = out.worldToView * out.projection;
        out.eye[0]      = out.viewToWorld.m[12];
        out.eye[1]      = out.viewToWorld.m[13];
        out.eye[2]      = out.viewToWorld.m[14];
        out.nearZ       = -p[14] / p[10];
        out.valid       = out.nearZ > 0.0f && Finite(out.nearZ);
        return out.valid;
    }

    void TexelCentre(const Snapshot& s, uint32_t i, uint32_t j, double& ndcX, double& ndcY)
    {
        const double x0 = static_cast<double>(i) * s.block;
        const double x1 = std::min<double>(x0 + s.block, s.pixelsX);
        const double y0 = static_cast<double>(j) * s.block;
        const double y1 = std::min<double>(y0 + s.block, s.pixelsY);
        // The mean of the block's samples: pixel k's at k + pixelCentre.
        const double c  = static_cast<double>(s.pixelCentre) - 0.5;
        ndcX            = (x0 + x1 + 2.0 * c) / static_cast<double>(s.pixelsX) - 1.0;
        ndcY            = 1.0 - (y0 + y1 + 2.0 * c) / static_cast<double>(s.pixelsY);
    }

    void Exclude(Snapshot& s, const float boxMin[3], const float boxMax[3])
    {
        if (!s.valid || !s.camera.valid || !s.width || !s.height) return;
        Rect rect;
        if (!Project(s.camera, boxMin, boxMax, 0.0, rect))
        {
            // It reaches the camera: where it was cannot be told, so nothing of this snapshot occludes.
            s.valid = false;
            return;
        }
        if (rect.x1 < -1.0 || rect.x0 > 1.0 || rect.y1 < -1.0 || rect.y0 > 1.0) return;
        // The texels in pixels of the viewport, then one more texel around.
        const double px0 = (std::max(rect.x0, -1.0) + 1.0) * 0.5 * s.pixelsX;
        const double px1 = (std::min(rect.x1, 1.0) + 1.0) * 0.5 * s.pixelsX;
        const double py0 = (1.0 - std::min(rect.y1, 1.0)) * 0.5 * s.pixelsY;
        const double py1 = (1.0 - std::max(rect.y0, -1.0)) * 0.5 * s.pixelsY;
        const int32_t i0 = std::max<int32_t>(0, static_cast<int32_t>(px0 / s.block) - 1);
        const int32_t i1 = std::min<int32_t>(static_cast<int32_t>(s.width) - 1, static_cast<int32_t>(px1 / s.block) + 1);
        const int32_t j0 = std::max<int32_t>(0, static_cast<int32_t>(py0 / s.block) - 1);
        const int32_t j1 = std::min<int32_t>(static_cast<int32_t>(s.height) - 1, static_cast<int32_t>(py1 / s.block) + 1);
        for (int32_t j = j0; j <= j1; ++j)
            for (int32_t i = i0; i <= i1; ++i)
            {
                const std::size_t at = static_cast<std::size_t>(j) * s.width + static_cast<std::size_t>(i);
                s.nearZ[at] = kSky;
                s.farZ[at]  = kSky;
            }
    }

    void BlockOf(const float* z, uint32_t n, float& nearZ, float& farZ)
    {
        nearZ = kSky;
        farZ  = 0.0f;
        bool sky = false;
        for (uint32_t k = 0; k < n * n; ++k)
        {
            if (!(z[k] < kSky)) sky = true;
            nearZ = std::min(nearZ, z[k]);
            farZ  = std::max(farZ, z[k]);
        }
        if (sky || n < 2)
        {
            if (sky) farZ = kSky;
            return;
        }
        // 1/z bilinear between the corners: exact on a plane.
        const float last = static_cast<float>(n - 1);
        const float c00 = 1.0f / z[0], c10 = 1.0f / z[n - 1], c01 = 1.0f / z[(n - 1) * n], c11 = 1.0f / z[n * n - 1];
        for (uint32_t y = 0; y < n; ++y)
            for (uint32_t x = 0; x < n; ++x)
            {
                const float u = static_cast<float>(x) / last, v = static_cast<float>(y) / last;
                const float inv   = (c00 * (1 - u) + c10 * u) * (1 - v) + (c01 * (1 - u) + c11 * u) * v;
                const float plane = inv > 0.0f ? 1.0f / inv : kSky;
                const float d     = z[y * n + x];
                if (std::fabs(d - plane) > kPlaneAbsolute + kPlaneRelative * d)
                {
                    nearZ = -nearZ;
                    return;
                }
            }
    }

    void Buffer::Clear()
    {
        m_valid     = false;
        m_occluding = 0;
    }

    float Buffer::At(uint32_t level, uint32_t x, uint32_t y) const
    {
        if (level >= m_levels.size()) return kSky;
        const Level& l = m_levels[level];
        if (x >= l.width || y >= l.height) return kSky;
        return l.depth[static_cast<std::size_t>(y) * l.width + x];
    }

    bool Buffer::Build(const Snapshot& s, const Camera& now, uint32_t frame, const Params& params)
    {
        Clear();
        m_params = params;
        m_camera = now;
        if (!s.valid || !s.camera.valid || !now.valid || !s.width || !s.height || !s.pixelsX || !s.pixelsY || !s.block) return false;
        if (s.nearZ.size() != static_cast<std::size_t>(s.width) * s.height || s.farZ.size() != s.nearZ.size()) return false;
        if (frame - s.frame > params.maxAge) return false; // unsigned: a snapshot "from the future" is too old as well
        const double dx = now.eye[0] - s.camera.eye[0], dy = now.eye[1] - s.camera.eye[1], dz = now.eye[2] - s.camera.eye[2];
        if (!(dx * dx + dy * dy + dz * dz <= static_cast<double>(params.maxJump) * params.maxJump)) return false;

        const uint32_t w = s.width, h = s.height;
        m_width = w, m_height = h;
        m_pixelsX = s.pixelsX, m_pixelsY = s.pixelsY, m_block = s.block;
        const std::size_t n = static_cast<std::size_t>(w) * h;
        m_landed.assign(n, 0.0f);
        m_count.assign(n, 0u);

        // Each source block that is one surface (and not beside a jump) lands where its far point is seen now.
        const Mat4   toNow = s.camera.viewToWorld * now.worldToClip;
        const double moved = std::sqrt(dx * dx + dy * dy + dz * dz);
        // The angle of a texel of the snapshot (its x extent in radians, near the centre of the screen).
        const double texelAngle = 2.0 * s.block / (static_cast<double>(s.pixelsX) * s.camera.projection.m[0]);
        // With no skew in the projection, a texel's ray is (a, b, 1) in the old view: a by column, b by row. Its far
        // point (a f, b f, f) lands at f * (a r0 + b r1 + r2) + r3 in the new clip space, ri the rows of toNow; what
        // depends on the column and on the row alone is made once.
        m_columns.resize(w);
        m_rows.resize(h);
        Term_* const column = m_columns.data();
        Term_* const row    = m_rows.data();
        const double* pm = s.camera.projection.m;
        const double* tn = toNow.m;
        for (uint32_t i = 0; i < w; ++i)
        {
            double ndcX, ndcY;
            TexelCentre(s, i, 0, ndcX, ndcY);
            const double ax = (ndcX - pm[8]) / pm[0];
            column[i] = { static_cast<float>(ax), 0.0f, static_cast<float>(ax * tn[0]), static_cast<float>(ax * tn[1]), static_cast<float>(ax * tn[3]) };
        }
        for (uint32_t j = 0; j < h; ++j)
        {
            double ndcX, ndcY;
            TexelCentre(s, 0, j, ndcX, ndcY);
            const double by = (ndcY - pm[9]) / pm[5];
            row[j] = { 0.0f, static_cast<float>(by), static_cast<float>(by * tn[4] + tn[8]), static_cast<float>(by * tn[5] + tn[9]),
                       static_cast<float>(by * tn[7] + tn[11]) };
        }
        const float r3[4] = { static_cast<float>(tn[12]), static_cast<float>(tn[13]), static_cast<float>(tn[14]), static_cast<float>(tn[15]) };
        const float halfX = 0.5f * static_cast<float>(s.pixelsX) / static_cast<float>(s.block);
        const float halfY = 0.5f * static_cast<float>(s.pixelsY) / static_cast<float>(s.block);
        for (uint32_t j = 0; j < h; ++j)
            for (uint32_t i = 0; i < w; ++i)
            {
                const std::size_t at = static_cast<std::size_t>(j) * w + i;
                const float       f = s.farZ[at], nz = s.nearZ[at];
                if (!(f < kSky) || !(nz > 0.0f) || !(f >= nz)) continue;
                const float tolerance = params.jumpAbsolute + params.jumpRelative * f;
                bool jump = false;
                const int32_t ox[4] = { -1, 1, 0, 0 }, oy[4] = { 0, 0, -1, 1 };
                for (int k = 0; k < 4 && !jump; ++k)
                {
                    const int32_t x = static_cast<int32_t>(i) + ox[k], y = static_cast<int32_t>(j) + oy[k];
                    if (x < 0 || y < 0 || x >= static_cast<int32_t>(w) || y >= static_cast<int32_t>(h)) continue;
                    const std::size_t nb = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
                    const float       nf = s.farZ[nb], nn = std::fabs(s.nearZ[nb]);
                    // The sky beside it, or a gap between the two ranges of depth: an edge runs along the border.
                    if (!(nf < kSky) || nn > f + tolerance || nf < nz - tolerance) jump = true;
                }
                if (jump) continue;
                // Placed at its far depth, the block's surface is off by the parallax of its spread: from a camera that
                // moved `moved` yards, at most moved * (1/near - 1/far) radians. More than half a texel: no occluder.
                if (moved * (1.0 / nz - 1.0 / f) > 0.5 * texelAngle) continue;

                // The far point (ax f, by f, f) of the ray in the old view, in the new clip space.
                const float cx = f * (column[i].x + row[j].x) + r3[0];
                const float cy = f * (column[i].y + row[j].y) + r3[1];
                const float cw = f * (column[i].w + row[j].w) + r3[3];
                if (!(cw > now.nearZ)) continue;
                const float x = cx / cw, y = cy / cw;
                if (!(x >= -1.0f && x < 1.0f && y > -1.0f && y <= 1.0f)) continue;
                // The surface of the block lies between its near and its far depth along each ray: pushed back by the
                // spread times the ray's length per yard of depth, it is behind wherever it really is.
                const float rayLength = std::sqrt(1.0f + column[i].a * column[i].a + row[j].b * row[j].b);
                const float depth     = cw + (f - nz) * rayLength + params.slack;
                // The same grid as the snapshot's: `block` pixels of the viewport a texel.
                const uint32_t tx = std::min<uint32_t>(w - 1, static_cast<uint32_t>((x + 1.0f) * halfX));
                const uint32_t ty = std::min<uint32_t>(h - 1, static_cast<uint32_t>((1.0f - y) * halfY));
                const std::size_t t = static_cast<std::size_t>(ty) * w + tx;
                m_landed[t] = std::max(m_landed[t], depth);
                ++m_count[t];
            }

        // A texel occludes when it and its eight neighbours were landed on, at the farthest of the nine: a 3 x 3 filter
        // of the farthest, a texel no block landed on counting as the sky (rows, then columns).
        for (std::size_t k = 0; k < n; ++k)
            if (!m_count[k]) m_landed[k] = kSky;
        m_rowMax.assign(n, kSky);
        for (uint32_t j = 0; j < h; ++j)
        {
            const float* in  = &m_landed[static_cast<std::size_t>(j) * w];
            float*       out = &m_rowMax[static_cast<std::size_t>(j) * w];
            for (uint32_t i = 1; i + 1 < w; ++i) out[i] = std::max(std::max(in[i - 1], in[i]), in[i + 1]);
        }
        if (m_levels.empty()) m_levels.resize(1);
        Level& base = m_levels[0];
        base.width = w, base.height = h;
        base.depth.assign(n, kSky);
        for (uint32_t j = 1; j + 1 < h; ++j)
        {
            const float* up   = &m_rowMax[static_cast<std::size_t>(j - 1) * w];
            const float* mid  = up + w;
            const float* down = mid + w;
            float*       out  = &base.depth[static_cast<std::size_t>(j) * w];
            for (uint32_t i = 1; i + 1 < w; ++i)
            {
                const float d = std::max(std::max(up[i], mid[i]), down[i]);
                out[i]        = d;
                m_occluding += d < kSky;
            }
        }

        // The pyramid: each texel the farthest of the (up to) four below it (the levels' storage kept from frame to frame).
        uint32_t level = 0;
        while (m_levels[level].width > 1 || m_levels[level].height > 1)
        {
            if (m_levels.size() < level + 2) m_levels.resize(level + 2);
            const Level& below = m_levels[level];
            Level&       next  = m_levels[level + 1];
            next.width  = (below.width + 1) / 2;
            next.height = (below.height + 1) / 2;
            next.depth.resize(static_cast<std::size_t>(next.width) * next.height);
            for (uint32_t y = 0; y < next.height; ++y)
            {
                const uint32_t y0 = y * 2, y1 = std::min(below.height - 1, y * 2 + 1);
                const float*   r0 = &below.depth[static_cast<std::size_t>(y0) * below.width];
                const float*   r1 = &below.depth[static_cast<std::size_t>(y1) * below.width];
                float*         out = &next.depth[static_cast<std::size_t>(y) * next.width];
                for (uint32_t x = 0; x < next.width; ++x)
                {
                    const uint32_t x0 = x * 2, x1 = std::min(below.width - 1, x * 2 + 1);
                    out[x] = std::max(std::max(r0[x0], r0[x1]), std::max(r1[x0], r1[x1]));
                }
            }
            ++level;
        }
        m_levels.resize(level + 1);
        m_valid = true;
        return true;
    }

    Buffer::Result Buffer::TestBox(const float boxMin[3], const float boxMax[3]) const
    {
        if (!m_valid) return Result::Unknown;
        Rect rect;
        if (!Project(m_camera, boxMin, boxMax, 1e-3, rect)) return Result::Near;
        if (rect.x1 < -1.0 || rect.x0 > 1.0 || rect.y1 < -1.0 || rect.y0 > 1.0) return Result::Outside;
        if (!m_occluding) return Result::Visible;
        int32_t x0, x1, y0, y1;
        Span(std::max(rect.x0, -1.0), std::min(rect.x1, 1.0), m_pixelsX, m_block, m_width, false, x0, x1);
        Span(std::max(rect.y0, -1.0), std::min(rect.y1, 1.0), m_pixelsY, m_block, m_height, true, y0, y1);
        // The coarsest level at which the rectangle spans at most four texels a side: each of them the farthest of
        // what it covers, a superset of the rectangle.
        uint32_t level = 0;
        while ((x1 - x0 > 3 || y1 - y0 > 3) && level + 1 < m_levels.size())
        {
            x0 >>= 1, x1 >>= 1, y0 >>= 1, y1 >>= 1;
            ++level;
        }
        const Level& l        = m_levels[level];
        const double  nearest = rect.nearest - static_cast<double>(m_params.slack);
        for (int32_t y = y0; y <= y1; ++y)
            for (int32_t x = x0; x <= x1; ++x)
            {
                const float d = l.depth[static_cast<std::size_t>(y) * l.width + static_cast<std::size_t>(x)];
                if (!(static_cast<double>(d) < nearest)) return Result::Visible;
            }
        return Result::Hidden;
    }
}
