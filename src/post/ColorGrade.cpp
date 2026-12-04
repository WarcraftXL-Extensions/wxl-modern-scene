// SPDX-License-Identifier: GPL-3.0-or-later
// Retail's colour grading arithmetic (see ColorGrade.hpp).

#include "post/ColorGrade.hpp"

#include <algorithm>
#include <cstring>

namespace scene::post::grade
{
    namespace
    {
        float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

        /// A slice read at (r, g) bilinearly between pixel centres (the sampler's linear filter, kept inside the slice).
        Rgb Slice(const Strip& lut, uint32_t slice, float r, float g)
        {
            const uint32_t n = lut.size;
            const float x = r * (n - 1), y = g * (n - 1);
            const uint32_t x0 = static_cast<uint32_t>(x), y0 = static_cast<uint32_t>(y);
            const uint32_t x1 = std::min(x0 + 1, n - 1), y1 = std::min(y0 + 1, n - 1);
            const float fx = x - x0, fy = y - y0;
            auto at = [&](uint32_t px, uint32_t py)
            {
                const uint8_t* p = lut.bgra + (static_cast<size_t>(py) * n * n + slice * n + px) * 4;
                return Rgb{p[2] / 255.0f, p[1] / 255.0f, p[0] / 255.0f};
            };
            const Rgb a = at(x0, y0), b = at(x1, y0), c = at(x0, y1), d = at(x1, y1);
            auto mix = [&](float va, float vb, float vc, float vd)
            {
                const float top = va + (vb - va) * fx, bottom = vc + (vd - vc) * fx;
                return top + (bottom - top) * fy;
            };
            return {mix(a.r, b.r, c.r, d.r), mix(a.g, b.g, c.g, d.g), mix(a.b, b.b, c.b, d.b)};
        }

        uint32_t U32(const uint8_t* p)
        {
            uint32_t v;
            std::memcpy(&v, p, 4);
            return v;
        }
    }

    Rgb Sample(const Strip& lut, Rgb in)
    {
        in = {Clamp01(in.r), Clamp01(in.g), Clamp01(in.b)};
        const float b = in.b * (lut.size - 1);
        const uint32_t b0 = static_cast<uint32_t>(b);
        const uint32_t b1 = std::min(b0 + 1, lut.size - 1);
        const float f = b - b0;
        const Rgb s0 = Slice(lut, b0, in.r, in.g), s1 = Slice(lut, b1, in.r, in.g);
        return {s0.r + (s1.r - s0.r) * f, s0.g + (s1.g - s0.g) * f, s0.b + (s1.b - s0.b) * f};
    }

    Rgb Grade(const Strip* a, float wa, const Strip* b, float wb, float intensity, Rgb in)
    {
        Rgb out = in;
        if (a && a->bgra)
        {
            const Rgb s = Sample(*a, in);
            const float w = wa * intensity;
            out = {out.r + (s.r - in.r) * w, out.g + (s.g - in.g) * w, out.b + (s.b - in.b) * w};
        }
        if (b && b->bgra)
        {
            const Rgb s = Sample(*b, in);
            const float w = wb * intensity;
            out = {out.r + (s.r - in.r) * w, out.g + (s.g - in.g) * w, out.b + (s.b - in.b) * w};
        }
        return {Clamp01(out.r), Clamp01(out.g), Clamp01(out.b)};
    }

    void Fader::Update(uint32_t fdid, float dt)
    {
        const float step = dt > 0.0f ? dt / m_seconds : 0.0f;
        if (fdid != m_to)
        {
            // The table showing becomes the one going out, at the weight it reached; the older one is dropped.
            m_from = m_to;
            m_fromW = m_toW;
            m_to = fdid;
            m_toW = 0.0f;
        }
        m_fromW = std::max(0.0f, m_fromW - step);
        m_toW = std::min(1.0f, m_toW + step);
        if (!m_to)
            m_toW = 0.0f;
        if (m_fromW <= 0.0f)
            m_from = 0;
    }

    Mix Fader::Current() const
    {
        return {m_from, m_to, m_from ? m_fromW : 0.0f, m_to ? m_toW : 0.0f};
    }

    bool ParseBlp(const uint8_t* file, size_t size, Blp& out)
    {
        // magic, type, encoding, alphaDepth, alphaType, hasMips, width, height, 16 offsets, 16 sizes, 256 palette entries
        if (!file || size < 148 || std::memcmp(file, "BLP2", 4) != 0 || U32(file + 4) != 1)
            return false;
        const uint8_t encoding = file[8], alphaDepth = file[9];
        const uint32_t w = U32(file + 12), h = U32(file + 16), offset = U32(file + 20), bytes = U32(file + 84);
        if (!IsStrip(w, h) || offset > size || bytes > size - offset)
            return false;
        if (encoding == 3 && bytes >= static_cast<size_t>(w) * h * 4)
        {
            out = {w, h, false, file + offset, static_cast<size_t>(w) * h * 4};
            return true;
        }
        if (encoding == 2 && alphaDepth == 0 && w % 4 == 0 && h % 4 == 0 && bytes >= static_cast<size_t>(w / 4) * (h / 4) * 8)
        {
            out = {w, h, true, file + offset, static_cast<size_t>(w / 4) * (h / 4) * 8};
            return true;
        }
        return false;
    }
}
