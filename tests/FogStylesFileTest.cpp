// SPDX-License-Identifier: GPL-3.0-or-later
// A fog_styles.json as the game reads it: a file written for the extension that draws the fog (its styles hold wall, vfog and
// liquidFog members besides the fog's own) must read here without a note and choose styles for the maps it names. The file is
// the one named by WXL_FOG_STYLES_FILE (no default); without it the test is skipped (code 77).

#include "Check.hpp"

#include "fog/FogStyles.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
    using check::Check;
    using namespace scene::fog::styles;

    void Shipped(const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        StyleSet set;
        std::string error;
        const bool read = !text.empty() && Parse(text, set, error);
        if (!read)
            std::printf("     %s\n", error.empty() ? "the file is empty or could not be opened" : error.c_str());
        Check(read, "the file is a version 1 style file");
        if (!read)
            return;
        for (const std::string& note : set.notes)
            std::printf("     note: %s\n", note.c_str());
        Check(set.notes.empty(), "it reads without a note: the drawing side's members are skipped, the fog's are known");
        Check(set.defaultStyle < set.styles.size(), "its default style is one of its styles");
        bool rulesFit = true;
        for (const Rule& rule : set.rules)
            rulesFit = rulesFit && rule.style < set.styles.size();
        Check(rulesFit, "every rule names one of its styles");
        // Each map a rule names gets a style the file holds, and the choice is the same twice.
        bool chosen = true;
        for (const Rule& rule : set.rules)
        {
            Where where;
            where.map = rule.map;
            where.x = rule.x;
            where.y = rule.y;
            const Choice a = Choose(set, where);
            const Choice b = Choose(set, where);
            chosen = chosen && a.base < set.styles.size() && a.key == b.key && !a.why.empty();
        }
        Check(chosen, "each map its rules name gets a style of the file, the same each time");
    }
}

int main()
{
    constexpr int kSkipped = 77;
    const char* path = std::getenv("WXL_FOG_STYLES_FILE");
    if (!path || !*path)
    {
        std::printf("skipped: the style file needs WXL_FOG_STYLES_FILE\n");
        return kSkipped;
    }
    Shipped(path);
    return check::Finish();
}
