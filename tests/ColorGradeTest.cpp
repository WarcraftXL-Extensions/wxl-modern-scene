// SPDX-License-Identifier: GPL-3.0-or-later
// The colour grading arithmetic: a lookup strip sampled (an identity strip leaves the image as it is, the slice and the
// interpolation between slices and pixels are right), the pass's weights, the table a light state asks for, one table
// giving way to the next, and the BLP header of a strip, on made-up tables (no client, no data).

#include "Check.hpp"
#include "post/ColorGrade.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
    using check::Check;
    using namespace scene::post::grade;

    bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
    bool Near(Rgb a, Rgb b, float eps = 1e-4f) { return Near(a.r, b.r, eps) && Near(a.g, b.g, eps) && Near(a.b, b.b, eps); }

    /// A strip whose pixel (slice b, column r, row g) holds `f(r / (n - 1), g / (n - 1), b / (n - 1))` as bytes.
    template <class F>
    std::vector<uint8_t> Make(uint32_t n, F f)
    {
        std::vector<uint8_t> px(static_cast<size_t>(n) * n * n * 4);
        for (uint32_t g = 0; g < n; ++g)
            for (uint32_t b = 0; b < n; ++b)
                for (uint32_t r = 0; r < n; ++r)
                {
                    const Rgb c = f(r / float(n - 1), g / float(n - 1), b / float(n - 1));
                    uint8_t* p = &px[(static_cast<size_t>(g) * n * n + b * n + r) * 4];
                    p[0] = static_cast<uint8_t>(std::lround(c.b * 255)), p[1] = static_cast<uint8_t>(std::lround(c.g * 255)),
                    p[2] = static_cast<uint8_t>(std::lround(c.r * 255)), p[3] = 255;
                }
        return px;
    }

    void Identity()
    {
        for (uint32_t n : {4u, 16u, 32u})
        {
            const auto px = Make(n, [](float r, float g, float b) { return Rgb{r, g, b}; });
            const Strip lut{n, px.data()};
            bool all = true;
            for (float r : {0.0f, 0.1f, 0.37f, 0.5f, 0.93f, 1.0f})
                for (float g : {0.0f, 0.25f, 0.61f, 1.0f})
                    for (float b : {0.0f, 0.05f, 0.5f, 0.77f, 1.0f})
                        all = all && Near(Sample(lut, {r, g, b}), {r, g, b}, 0.003f);
            char what[96];
            std::snprintf(what, sizeof what, "identity strip of %u slices: the image comes back unchanged", n);
            Check(all, what);
        }
    }

    void SlicesAndInterpolation()
    {
        // Red = 1 - r, green = g, blue = b: the red column and the slice order show in the answer.
        const auto px = Make(32, [](float r, float g, float b) { return Rgb{1 - r, g, b}; });
        const Strip lut{32, px.data()};
        Check(Near(Sample(lut, {0, 0.5f, 0.25f}), {1, 0.5f, 0.25f}, 0.003f), "red read along a slice's columns (0 gives the first column)");
        Check(Near(Sample(lut, {1, 0, 1}), {0, 0, 1}, 0.003f), "the last slice holds blue 1, its last column red 1");
        // A table whose slices hold a constant of their own: the blue between two slices mixes their constants.
        const auto slices = Make(4, [](float, float, float b) { return Rgb{b * 0.9f, 0.0f, 0.0f}; });
        const Strip steps{4, slices.data()};
        const Rgb mid = Sample(steps, {0.5f, 0.5f, 0.5f});  // b = 1.5 of 3: half between slice 1 and slice 2
        Check(Near(mid.r, (1.0f / 3 + 2.0f / 3) / 2 * 0.9f, 0.004f), "blue between two slices: their mean at the half");
        const Rgb quarter = Sample(steps, {0.5f, 0.5f, 1.0f / 3 + 1.0f / 12});  // a quarter of the way from slice 1 to 2
        Check(Near(quarter.r, (1.0f / 3 * 0.75f + 2.0f / 3 * 0.25f) * 0.9f, 0.004f), "blue a quarter between slices: weighted 3 to 1");
        // Inside a slice: green rises with rows, the middle of two rows is their mean.
        const auto rows = Make(4, [](float, float g, float) { return Rgb{0, g, 0}; });
        const Strip ramp{4, rows.data()};
        Check(Near(Sample(ramp, {0.2f, 0.5f / 3 + 0.0f, 0.3f}).g, 0.5f / 3, 0.004f), "a pixel of its own: the row's value");
        Check(Near(Sample(ramp, {0.0f, 0.5f / 3, 0.0f}).g, 0.5f / 3, 0.004f) && Near(Sample(ramp, {0, 1.0f / 6, 0}).g, 1.0f / 6, 0.004f),
              "between two rows: their mean");
        Check(Near(Sample(ramp, {0, 2.0f, 0}).g, 1.0f, 0.004f) && Near(Sample(ramp, {0, -1.0f, 0}).g, 0.0f, 0.004f), "out-of-range input is clamped");
    }

    void Weights()
    {
        const auto invert = Make(16, [](float r, float g, float b) { return Rgb{1 - r, 1 - g, 1 - b}; });
        const auto ident = Make(16, [](float r, float g, float b) { return Rgb{r, g, b}; });
        const Strip a{16, invert.data()}, id{16, ident.data()};
        const Rgb in{0.2f, 0.6f, 0.4f};
        Check(Near(Grade(&a, 1, nullptr, 0, 1, in), {0.8f, 0.4f, 0.6f}, 0.01f), "one table at weight 1: its colour");
        Check(Near(Grade(&a, 1, nullptr, 0, 0, in), in), "intensity 0: the image as drawn");
        Check(Near(Grade(&a, 1, nullptr, 0, 0.5f, in), {0.5f, 0.5f, 0.5f}, 0.01f), "intensity 0.5: halfway to the table");
        Check(Near(Grade(&a, 0.5f, &id, 0.5f, 1, in), {0.5f, 0.5f, 0.5f}, 0.01f), "two tables at half each: the mean of both");
        Check(Near(Grade(&a, 0, &a, 0, 1, in), in), "weights 0: the image as drawn");
        Check(Near(Grade(&id, 1, &id, 0, 1, in), in, 0.003f), "identity table: no change");
    }

    void Selection()
    {
        WXL_LightState s{};
        s.valid = 1;
        s.colorGradingFdid = 1859361;
        s.darkerColorGradingFdid = 77;
        Check(Select(s) == 1859361, "the light state's colour grading table is the one asked for");
        s.colorGradingFdid = 0;
        Check(Select(s) == 0, "a state with no table asks for none (the pass is skipped)");
        s.valid = 0;
        s.colorGradingFdid = 5;
        Check(Select(s) == 0, "a state that is not valid asks for none");
        Check(!Mix{}.Active() && !Mix{0, 0, 1, 1}.Active() && Mix{5, 0, 0.1f, 0}.Active(), "a mix with no table or no weight draws nothing");
    }

    void Fading()
    {
        Fader f(1.0f);
        f.Update(0, 0.1f);
        Check(!f.Current().Active(), "no table asked: nothing to draw");
        f.Update(10, 0.0f);
        Check(f.Current().a == 0 && f.Current().b == 10 && Near(f.Current().wb, 0.0f), "a first table starts at weight 0");
        f.Update(10, 0.5f);
        Check(Near(f.Current().wb, 0.5f) && f.Current().a == 0, "and rises with time");
        f.Update(10, 2.0f);
        Check(Near(f.Current().wb, 1.0f), "to 1, no more");
        f.Update(20, 0.25f);
        Mix m = f.Current();
        Check(m.a == 10 && m.b == 20 && Near(m.wa, 0.75f) && Near(m.wb, 0.25f), "a new table: the old one fades out as the new one fades in");
        f.Update(20, 0.75f);
        m = f.Current();
        Check(m.a == 0 && m.b == 20 && Near(m.wb, 1.0f), "the old one is gone at the end");
        f.Update(0, 0.5f);
        m = f.Current();
        Check(m.a == 20 && m.b == 0 && Near(m.wa, 0.5f) && Near(m.wb, 0.0f), "no table asked: the last one fades out");
        f.Update(0, 1.0f);
        Check(!f.Current().Active(), "and the pass is skipped again");
        f.Update(30, 0.5f);
        f.Update(40, 0.25f);  // changed mid-fade: 30 goes out from 0.5, 40 comes in; the table before is dropped
        m = f.Current();
        Check(m.a == 30 && m.b == 40 && m.wa + m.wb <= 1.0001f, "a change during a fade keeps two tables and weights up to 1");
    }

    std::vector<uint8_t> Blp(uint32_t w, uint32_t h, uint8_t encoding, uint8_t alphaDepth, const std::vector<uint8_t>& pixels)
    {
        std::vector<uint8_t> f(1172 + pixels.size(), 0);
        std::memcpy(f.data(), "BLP2", 4);
        const uint32_t one = 1, offset = 1172, size = static_cast<uint32_t>(pixels.size());
        std::memcpy(&f[4], &one, 4);
        f[8] = encoding, f[9] = alphaDepth, f[10] = 8;
        std::memcpy(&f[12], &w, 4), std::memcpy(&f[16], &h, 4), std::memcpy(&f[20], &offset, 4), std::memcpy(&f[84], &size, 4);
        std::memcpy(&f[1172], pixels.data(), pixels.size());
        return f;
    }

    void Files()
    {
        const auto px = Make(32, [](float r, float g, float b) { return Rgb{r, g, b}; });
        auto file = Blp(1024, 32, 3, 0, px);
        scene::post::grade::Blp blp;
        Check(ParseBlp(file.data(), file.size(), blp) && blp.width == 1024 && blp.height == 32 && !blp.dxt1 && blp.data == file.data() + 1172 &&
                  blp.bytes == px.size(),
              "a 1024x32 uncompressed BLP2: a strip, level 0 where its offset says");
        const Strip lut{32, blp.data};
        Check(Near(Sample(lut, {0.3f, 0.6f, 0.9f}), {0.3f, 0.6f, 0.9f}, 0.003f), "sampled straight from the file's bytes");
        const std::vector<uint8_t> dxt(16384, 0);
        file = Blp(1024, 32, 2, 0, dxt);
        Check(ParseBlp(file.data(), file.size(), blp) && blp.dxt1 && blp.bytes == 16384, "a DXT1 strip too");
        file = Blp(512, 32, 3, 0, px);
        Check(!ParseBlp(file.data(), file.size(), blp), "a file that is not N*N x N is refused");
        file = Blp(1024, 32, 3, 0, std::vector<uint8_t>(100));
        Check(!ParseBlp(file.data(), file.size(), blp), "a level cut short is refused");
        file = Blp(1024, 32, 1, 0, px);
        Check(!ParseBlp(file.data(), file.size(), blp), "a paletted file is refused");
        Check(!ParseBlp(nullptr, 0, blp) && IsStrip(16, 4) && IsStrip(1024, 32) && !IsStrip(16, 16), "strip shapes");
    }
}

int main()
{
    Identity();
    SlicesAndInterpolation();
    Weights();
    Selection();
    Fading();
    Files();
    return check::Finish();
}
