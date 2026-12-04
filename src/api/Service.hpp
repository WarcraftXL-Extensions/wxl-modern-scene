// SPDX-License-Identifier: GPL-3.0-or-later
// Publishing wxl.scene.

#pragma once

#include "api/SceneApi.h"

namespace scene::service
{
    const WXL_SceneApi& Table();
    /// Publishes the table under its name and version. False when the core refused.
    bool Publish();
    /// Publishes wxl.scene.occlusion.
    bool PublishOcclusion();
}
