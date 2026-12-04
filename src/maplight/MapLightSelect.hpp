// SPDX-License-Identifier: GPL-3.0-or-later
// The hand-placed lights of a retail map given to the draws of the client's world model scene as its own point lights, after the
// client's own selection of a draw's lights has chosen: models and map object doodads, map object groups, terrain chunks,
// ground clutter and liquids. Nothing of the client's grid is linked or changed; any other scene (a model frame's, the character
// screen's) is passed through untouched.
//
// The client's selection adds to a draw's lighting every light of the scene's list, then every point light of its grid in the
// cells the draw's sphere covers, and the lighting keeps the 4 nearest the sphere's centre among the visible point lights (the
// terrain keeps 3). After that selection has made its choice for a draw of the world's scene, this extension fills the draw's
// 4 places again by its own choice (State::Choose): the client's own lights whose colour is black, and the model lights, are
// given up, and every map light whose reach touches the draw is offered, the most each gives the draw first. A map's lights
// are never freed: a draw's lighting keeps pointers to the lights it was given until it is lit again.

#pragma once

#include <wxl/Intercept.hpp>

namespace scene::maplight
{
    class Hooks
    {
    public:
        /// Follows the client's selection of a draw's lights, and marks which kind of draw asks it. A function that cannot be
        /// followed is logged; without the selection no map light is given to the client's draws (the service still answers).
        void Start();

    private:
        wxl::Interception m_select;
        wxl::Interception m_marks[10];
    };

    /// A world frame begins: the marks of the kinds are cleared (a call the client left by a jump leaves one raised).
    void ResetMarks();
}
