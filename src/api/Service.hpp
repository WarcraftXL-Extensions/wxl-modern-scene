// SPDX-License-Identifier: GPL-3.0-or-later
// Publishing wxl.scene, wxl.scene.occlusion, wxl.scene.fog and wxl.maplight.

#pragma once

#include <wxl/abi/MapLight.h>
#include <wxl/abi/Scene.h>
#include <wxl/abi/SceneFog.h>

namespace scene::service
{
    const WXL_SceneApi& Table();
    /// Publishes the table under its name and version. False when the core refused.
    bool Publish();
    /// Publishes wxl.scene.occlusion.
    bool PublishOcclusion();
    /// Publishes wxl.scene.fog.
    bool PublishFog();
    /// Publishes wxl.maplight.
    bool PublishMapLight();
}
