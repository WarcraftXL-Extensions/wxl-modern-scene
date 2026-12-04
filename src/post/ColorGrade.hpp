// SPDX-License-Identifier: GPL-3.0-or-later
// Retail's colour grading read natively: the lookup table of the light state (a strip of N slices, N x N wide and N high),
// how the pass samples it (the same arithmetic as programs/ColorGrade.hlsl, here for the tests), which table a light state
// asks for, and how one table gives way to the next. No client code.

#pragma once

#include <wxl/abi/Light.h>

#include <cstddef>
#include <cstdint>

namespace scene::post::grade
{
    /// A lookup table as a strip: `size` slices side by side, each `size` x `size` (a 1024x32 file: 32 slices of 32x32).
    /// Slice = blue, column in a slice = red, row = green; pixels are B,G,R,A bytes, row 0 first (the file's order).
    struct Strip
    {
        uint32_t size = 0;
        const uint8_t* bgra = nullptr;
    };

    /// A strip's file shape: a height of 2 or more and a width of height squared.
    constexpr bool IsStrip(uint32_t width, uint32_t height) { return height >= 2 && height <= 256 && width == height * height; }

    struct Rgb
    {
        float r, g, b;
    };

    /// The table's colour for an input colour (0..1 each): the two neighbouring blue slices, each read bilinearly in red and
    /// green between the centres of its pixels, then mixed by the fraction of blue. An identity table returns the input.
    Rgb Sample(const Strip& lut, Rgb in);

    /// The pass's colour: the input moved by each table's change, each by its weight and the intensity (0..1):
    /// in + intensity * (wa * (A(in) - in) + wb * (B(in) - in)). A null table counts as weight 0.
    Rgb Grade(const Strip* a, float wa, const Strip* b, float wb, float intensity, Rgb in);

    /// The table a light state asks for: its ColorGradingFileDataID, 0 (no grading) when the state is not valid.
    inline uint32_t Select(const WXL_LightState& state) { return state.valid ? state.colorGradingFdid : 0; }

    /// What the pass draws: table `a` at weight `wa` and table `b` at weight `wb` (a FileDataID of 0: none, weight 0).
    struct Mix
    {
        uint32_t a = 0, b = 0;
        float wa = 0, wb = 0;
        bool Active() const { return (a && wa > 0.0f) || (b && wb > 0.0f); }
    };

    /// One table giving way to the next: when the asked table changes, the old one fades out and the new one in together over
    /// `seconds` (a change during a fade drops the older table). No table asked: the weights fall to 0 (no pass).
    class Fader
    {
    public:
        explicit Fader(float seconds = 1.5f) : m_seconds(seconds > 0.0f ? seconds : 0.001f) {}
        /// The table asked for now (0 none) and the time since the last call.
        void Update(uint32_t fdid, float dt);
        /// What to draw now; inactive once fully faded out or nothing is asked.
        Mix Current() const;

    private:
        uint32_t m_from = 0, m_to = 0;
        float m_fromW = 0, m_toW = 0;
        float m_seconds;
    };

    /// A BLP2 file's lookup table: its size, the pixel format and where level 0 lies.
    struct Blp
    {
        uint32_t width = 0, height = 0;
        bool dxt1 = false;             ///< else B,G,R,A bytes
        const uint8_t* data = nullptr; ///< level 0
        size_t bytes = 0;
    };

    /// Reads the header of a BLP2 holding a strip (uncompressed B,G,R,A or DXT1, level 0 inside the file). False: any other file.
    bool ParseBlp(const uint8_t* file, size_t size, Blp& out);
}
