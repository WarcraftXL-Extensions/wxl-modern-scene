// SPDX-License-Identifier: GPL-3.0-or-later
// What the map lights do (src/maplight): the colour of the lights of the retail map's light file, how a draw's lights are chosen
// and kept, and what the log tells about them. Every setting is followed live.

#pragma once

#include <wxl/Annotate.hpp>

struct WXL_SETTINGS("MapLight") MapLightSettings
{
    /// The map lights with an animation (the light file's sine, noise and noise step animations) flicker; how strong and how
    /// fast is a guess. Followed live.
    WXL_SETTING() bool MapLightFlicker = true;
    /// The log tells, each minute, the draws whose lights changed from one frame to the next with the same sphere, and at
    /// most one a second near the camera with its lights before and after (map lights probe). A diagnostic: off by default.
    WXL_SETTING() bool MapLightProbe = false;
    /// A terrain chunk's 4 lights are not chosen among the map lights (nor probed) inside the client's choice of lights for
    /// it, while a terrain draw reads every map light reaching a chunk through the service (LightsInChunk) and never reads
    /// those 4 (the choice cost some 5 us a chunk, 0.4 to 0.9 ms a frame in a city). The same picture. Off: chosen as for the
    /// other draws. With no terrain asking the service, the choice is made whatever this says.
    WXL_SETTING() bool MapLightTerrainSkipChoice = true;
    /// The map lights' processor time told part by part once a minute ("map lights cost:"): the lights chosen for the draws
    /// after the client's own selection by kind of draw (the client's function, our choice, our counts), the service and the
    /// lights' colours, in ms a frame; with MapLightChoiceKeep off, what keeping the draws' choices would do (the draws whose
    /// sphere was kept, and whether the kept choice was the same). Each draw's parts are read off the processor's time stamp
    /// counter. Nothing drawn changes.
    WXL_SETTING() bool MapLightCost = true;
    /// A draw's map lights chosen once for its sphere and given again at the next draws of the very same sphere, while the
    /// map's lights and their scale (the day) stay and no light of the client's is left in the draw: the choice depends on
    /// nothing else. One kept choice in 256 is chosen again and compared, the log counts those differing ("map lights
    /// cost"). The same picture. Off: chosen again at each draw.
    WXL_SETTING() bool MapLightChoiceKeep = false;
    /// A terrain chunk's ground box and the map lights reaching it kept for the chunk's square instead of worked out at each
    /// query (LightsInChunk); the rows are still made at each call, with the caller's camera and the frame's colours. A chunk
    /// reached by more lights than 48 is never kept, and one kept chunk in 256 is worked out again and compared ("map
    /// lights chunks"). The same picture. Off: worked out at each query.
    WXL_SETTING() bool MapLightTerrainKeep = true;
};
