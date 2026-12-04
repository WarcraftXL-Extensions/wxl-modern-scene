// SPDX-License-Identifier: GPL-3.0-or-later
// The checks of the test programs that share this header: each prints a line, and the failures are counted.

#pragma once

#include <cstdio>

namespace check
{
    inline int g_failures = 0;

    inline void Check(bool ok, const char* what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) ++g_failures;
    }

    /// Prints the verdict; the program's exit code.
    inline int Finish()
    {
        std::printf("%s (%d failure%s)\n", g_failures ? "FAILED" : "PASSED", g_failures, g_failures == 1 ? "" : "s");
        return g_failures ? 1 : 0;
    }
}
