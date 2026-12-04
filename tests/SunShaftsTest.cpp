// SPDX-License-Identifier: GPL-3.0-or-later
// The native sun shafts (post/SunShafts.hpp): the parameter block the program reads and the flags of its pass by the
// renderer's table version (wxl.gxnative v4), with no renderer.

#include "Check.hpp"

#include "post/SunShafts.hpp"

#include <cmath>

using check::Check;

int main()
{
    // wxl.gxnative v4: sun shafts parameter block and v4 stencil/depth/scene flag gating.
    namespace sun = scene::post::sun;
    const sun::Params sp = sun::BuildParams(0.55f);
    Check(sp.Bytes() == 16u && std::fabs(sp.rows[0][0] - 0.55f) < 1e-6f && sp.rows[0][1] > 0.5f &&
              sp.rows[0][2] > 0.8f && sp.rows[0][2] < 1.0f && sp.rows[0][3] > 0.1f,
          "sun shafts v4: 16-byte params pack strength, density, decay, exposure");
    const sun::Params clamped = sun::BuildParams(5.0f);
    Check(clamped.rows[0][0] == 2.0f && sun::BuildParams(-1.0f).rows[0][0] == 0.0f,
          "sun shafts v4: strength clamped to [0.0, 2.0]");
    Check(sun::PassFlags(3u) == 0u &&
              sun::PassFlags(4u) == (WXL_GX_NATIVE_READS_SCENE | WXL_GX_NATIVE_READS_LINEAR_DEPTH | WXL_GX_NATIVE_READS_STENCIL),
          "sun shafts v4: gated to apiVersion >= 4 with SCENE | LINEAR_DEPTH | STENCIL");
    return check::Finish();
}
