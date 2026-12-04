// SPDX-License-Identifier: GPL-3.0-or-later
// The view's end on retail maps: the client's far clip brought down to RetailViewDistance.
//
// The cut (client 3.3.5a 12340): World::s_farClip (0x00CD7748) is the one distance the world is drawn to. World::SetFarClip
// (0x00780800, the farclip variable's callback) bounds it (World::ValidateFarClip 0x00780770: 183.33 to 1583.33 yards on the
// newer maps) and marks the terrain's and map objects' pools dirty; CGCamera::UpdateCallback (0x00607B00) copies it into
// the camera's far plane each tick, which CSimpleCamera::SetGxProjectionAndView (0x00607CB0) hands to the projection;
// CWorldScene::Update (0x00795400) makes the cull frustum from that projection, which the terrain, map object and model
// culls test against; World::PrepareAreaOfInterest (0x00780860) loads the chunks within it. Lowering it needs no loading
// screen; raising it by more than 10 yards at once shows one, as when the variable is raised. World::LoadMap (0x00781430)
// sets it again from the variable on each map, so it is followed each frame. The variable and the saved configuration are
// not written.

#pragma once

namespace scene::fog::view
{
    /// RetailViewDistance (0: the client's far clip), followed live.
    void Configure(float distance);

    /// Each world frame: on a retail map (`retail`), the client's far clip brought to RetailViewDistance (never above the
    /// client's own); elsewhere, or with it 0, the client's given back.
    void Update(bool retail);

    /// The far clip in use now (World::s_farClip), in yards; 0 when it holds nothing sensible.
    float FarClip();

    /// Whether Update brought the far clip under the client's own this frame (RetailViewDistance on a retail map).
    bool Cut();

    /// The client's own far clip (its farclip variable, as the map's load or the variable last set it), in yards; 0 before
    /// the first frame.
    float ClientFarClip();
}
