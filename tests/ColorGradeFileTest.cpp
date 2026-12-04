// SPDX-License-Identifier: GPL-3.0-or-later
// A retail colour grading lookup file against the reader: the BLP named by WXL_GRADE_BLP (no default) is a strip and, when
// uncompressed, its white samples brighter than its black. Without it the test is skipped (code 77).

#include "Check.hpp"

#include "post/ColorGrade.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

using check::Check;
using namespace scene::post::grade;

int main()
{
    const char* path = std::getenv("WXL_GRADE_BLP");
    if (!path || !*path)
    {
        std::printf("skip: WXL_GRADE_BLP names no lookup file\n");
        return 77;
    }
    std::ifstream in(path, std::ios::binary);
    const std::vector<uint8_t> real((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Blp r;
    Check(ParseBlp(real.data(), real.size(), r), "the retail file in WXL_GRADE_BLP is a strip");
    if (!r.dxt1)
    {
        const Strip s{r.height, r.data};
        const Rgb black = Sample(s, {0, 0, 0}), white = Sample(s, {1, 1, 1});
        std::printf("     retail LUT: black -> %.3f %.3f %.3f, white -> %.3f %.3f %.3f\n", black.r, black.g, black.b, white.r, white.g, white.b);
        Check(white.r > black.r && white.g > black.g && white.b > black.b, "its white is brighter than its black");
    }
    return check::Finish();
}
