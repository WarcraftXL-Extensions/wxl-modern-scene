<div align="center">

<img src="docs/assets/banner.svg" alt="wxl-modern-scene" width="100%">

[![License](https://img.shields.io/badge/license-GPLv3-d49a45?style=flat-square&labelColor=0a0a0a)](LICENSE)
[![Client](https://img.shields.io/badge/client-3.3.5a%20·%2012340-c9ccd1?style=flat-square&labelColor=0a0a0a)](#-install)
[![SDK](https://img.shields.io/badge/SDK-1.3-d49a45?style=flat-square&labelColor=0a0a0a)](https://github.com/WarcraftXL/wxl-sdk)
[![Services](https://img.shields.io/badge/services-2-c9ccd1?style=flat-square&labelColor=0a0a0a)](#%EF%B8%8F-for-developers)

[Install](#-install) · [Settings](#%EF%B8%8F-settings) · [For developers](#%EF%B8%8F-for-developers) · [Build](#-build-from-source) · [Troubleshooting](#-troubleshooting)

</div>

---

## ✨ What it does

wxl-modern-scene is a [WarcraftXL](https://github.com/WarcraftXL/wxl-core) extension that gives every other
extension two things the 3.3.5a client never exposes, once a frame:

- **The depth of the world**, as a texture: how far from the camera each pixel of terrain, map objects and models is.
- **The normals of the world**, in view space, as a texture: which way each of those pixels faces.

It is the common footing for effects that need to know the shape of the scene: water coloured and refracted by how deep
it is, retail-style fog, local lights lit by the scene's depth, ambient occlusion. Each of them asks the
[`wxl.scene`](#%EF%B8%8F-for-developers) service instead of making its own copy.

Nothing is read back to the CPU and no data file is changed: the extension changes which depth surface the client draws
into, and makes the normals from it in one pass.

- **Depth through INTZ.** From the first world pass of a frame, the client draws into a depth surface of format
  `INTZ` (a depth buffer a shader can sample; NVIDIA, AMD and Intel all offer it) in place of its own. The extension
  asks the device first (`CheckDeviceFormat` and `CheckDepthStencilMatch`) and writes what it found at start. The
  client's own depth surface comes back at the end of the world, before the interface is drawn.
- **Normals rebuilt from the depth.** One pass over the screen, once a frame, reads the depth and writes the
  view-space normal of each pixel: on each axis it takes the neighbour whose depth is closest to the pixel's, so the
  last pixel of a surface keeps that surface's normal. No pixel shader of any extension has to change.
- **At the right moment.** The depth buffer is cleared when the world starts. At the first liquid pass the opaque
  world (terrain, map objects, opaque models) is in it and the transparent things and the water are not: the normals
  are made then, and that is the moment an effect that sits under the water reads the scene. When the world is done the
  whole depth is there.
- **Survives the device.** The textures live in the default pool: they are released before the client releases its
  own device resources (ahead of its `Reset`, or of the device's destruction) and made again at the next world pass,
  for whatever size it brings.
- **Debug views.** The `Debug` setting draws the depth (near is white) or the normals over the whole screen after the
  world, to see in game that it works.
- **Occlusion.** A second service, [`wxl.scene.occlusion`](#the-occlusion), tells an extension which world boxes are
  surely hidden behind what it drew in the frames before, with no wait on the GPU: the extension that draws the big
  occluders says when the depth holds them, the depth is taken in blocks of 8 x 8 pixels and copied to the CPU frames
  later, then moved into the current camera at each frame. What is not known is never called hidden.

## 📦 Install

1. Install [WarcraftXL](https://github.com/WarcraftXL/wxl-core#-install).
2. Copy the `wxl-modern-scene` folder (`wxl-modern-scene.dll` and `wxl.json`) into `Extensions\`, next to `Wow.exe`.
3. Start the game.

```
World of Warcraft\
├── Wow.exe
├── WarcraftXL.dll
└── Extensions\
    └── wxl-modern-scene\
        ├── wxl-modern-scene.dll
        └── wxl.json
```

The start of `Logs\wxl-core.log` says what the device can do:

```
wxl-modern-scene: service wxl.scene v1 published; the depth is captured from the first world pass
wxl-modern-scene: scene: depth via INTZ on <adapter> (1920x1080 backbuffer), normals in 16-bit float
wxl-modern-scene: scene: depth ready, INTZ 1920x1080 with normals
```

### Multisampling

**A readable depth cannot be multisampled, and Direct3D 9 wants the depth surface to be multisampled like the colour
target.** With `gxMultisample` above 1 in `WTF\Config.wtf` (8x is a common choice), the
extension says so in the log and the service answers that nothing is available:

```
wxl-modern-scene: scene: unavailable, the client draws with 8x multisampling (gxMultisample) ...
```

Three ways out, from the safest:

1. Set `gxMultisample` to `1` (in the game's graphics options or `Config.wtf`).
2. Turn `DropMultisampling` on: the extension takes multisampling out of the parameters of the next device reset
   (changing the resolution or the window mode). It does nothing until the client resets its device.
3. Turn `TryMultisampled` on: the readable depth is bound next to the multisampled target anyway. Direct3D 9 leaves
   that undefined. Tried on an AMD Radeon driver at 2x, 4x and 8x, it wrote the depth exactly (test below); an NVIDIA or
   Intel driver may draw garbage or fail. How the edges of the picture then look is not verified: judge it in game.

## ⚙️ Settings

The ini is `Extensions\wxl-modern-scene\wxl-modern-scene.ini` (written the first time), or `/wxl set`.

| Setting | Default | What it does |
|---|---|---|
| `Enabled` | on | Make the depth and normals. Off: the client's own depth buffer is untouched and the service says nothing is available. Takes effect at the next world pass. |
| `Normals` | on | Make the normals too. Off: depth only. |
| `NormalDivisor` | 1 | The normals are made at 1/n of the screen size per side (1 to 4): 2 is half size, a quarter of the pixels. |
| `Debug` | 0 | `1` draws the depth over the whole screen after the world (near is white, the sky is blue), `2` the normals (colours). `0` nothing. |
| `DebugRange` | 200 | The distance, in yards, that the depth view shows as black. |
| `DropMultisampling` | off | Take multisampling out of the next device reset ([above](#multisampling)). |
| `TryMultisampled` | off | Go ahead next to a multisampled back buffer anyway ([above](#multisampling)). |
| `Occlusion` | on | Offer the occlusion ([below](#the-occlusion)). Off: every box is answered "may be seen", nothing is drawn or copied for it. |
| `OcclusionVerify` | 16 | Boxes called hidden that are checked each frame by an occlusion query against the depth of that very frame (read back frames later, never waited for); a box found seen is counted as a miss and handed back to its consumer. 0: no check. |

Every setting takes effect at once (at the next world pass).

### Checking it in game

Set `Debug` to `1`: the screen shows the world as a grey picture, near things white and far things dark, the sky
dark blue. Set it to `2`: the normals, as colours (a floor is bright green, a wall facing you is olive, a wall facing
right is pink). Set it to `0` to go back. When the scene is not available (multisampling, no INTZ) the debug view draws
nothing, and the log says why.

## 🛠️ For developers

| | |
|---|---|
| Services | `wxl.scene` v1, declared in [src/api/SceneApi.h](src/api/SceneApi.h) (a consumer keeps a copy, and of [Scene.hpp](src/api/Scene.hpp) for the C++ side); `wxl.scene.occlusion` v1, declared in [src/api/SceneOcclusionApi.h](src/api/SceneOcclusionApi.h) and [SceneOcclusion.hpp](src/api/SceneOcclusion.hpp) |
| Events used | `OnFrame`, `OnWorldRender`, `OnLiquidRender`, `OnWorldSceneEnd`, `OnWorldRenderEnd`, `OnEndScene`, `OnDeviceLost`, `OnDeviceReset`, `OnWorldEnter`, `OnWorldLeave` |
| Hooks and patches | one interceptor, before and after `CGxDeviceD3d::IReleaseD3dResources` (below: the depth and normals, and the occlusion's targets, copies, queries and timers, are released there, before the client's release); it writes one pointer in the engine's device record while the world is drawn (below) |
| Permissions | none (no `low_level`) |
| Load stage | `engine` (the default) |

### The service

```cpp
#include "api/Scene.hpp"   // a copy of this header and of SceneApi.h

Service<Scene> scene;      // it may not be there: leave it alone when it is not

void OnLiquidRender(const LiquidRenderArgs&) override
{
    if (!scene) return;
    const WXL_SceneFrame frame = scene->Frame();
    if (!frame.valid || frame.stage < WXL_SCENE_STAGE_OPAQUE) return;

    auto* depth   = static_cast<IDirect3DTexture9*>(scene->DepthTexture());   // INTZ; not AddRef'd
    auto* normals = static_cast<IDirect3DTexture9*>(scene->NormalTexture());  // made now if not yet
    // bind them, point filtering, depth writes off, and draw the water
}
```

| Function | What it answers |
|---|---|
| `GetFrame(out)` | The state of this frame: `status`, `valid`, `stage`, a frame counter, `generation` (the textures were made again), the sizes, and the projection (below). Returns `valid`. |
| `GetDepthTexture()` | The `IDirect3DTexture9*` (INTZ), or null when not valid. `.r` is the raw depth-buffer value; sample it with point filtering. |
| `GetNormalTexture()` | The `IDirect3DTexture9*` of the normals, or null. `rgb = n / 2 + 1/2` (unit vectors facing the camera, in view space: x right, y up, z into the screen), `a = 1` on geometry and `0` on the sky. |
| `CaptureNormals()` | Makes this frame's normals now if they are not made; 1 when they can be read. |
| `LinearizeDepth(raw)` | A raw depth as yards along the view axis (0 for a frame that is not valid). |
| `ViewPosition(u, v, raw, out)` | The view-space position of a pixel, from its raw depth. |

The textures belong to the extension: do not release them, do not write to them. They are replaced when `generation`
changes and released on `OnDeviceLost`.

**Linearising in a shader.** With `d = (raw - zMin) / (zMax - zMin)` and the values from `GetFrame`:

```hlsl
float z = projA / (d - projB);                       // yards along the view axis
float x = (u * 2 - 1) * z / xScale;                  // u, v: 0..1 across the world's viewport, v down
float y = (1 - v * 2) * z / yScale;
```

`nearZ` and `farZ` are given too. `raw` at or past the far end of the range is the sky (the buffer is cleared to it).
`viewport` is the part of the texture the world is drawn into (0, 0, 1, 1 unless the world is letterboxed).

### When each thing is true

`frame.stage` says how far the current world pass has drawn:

| Stage | Moment | The depth holds |
|---|---|---|
| `NONE` | before the first world pass | nothing |
| `STARTED` | the world pass began, the buffer is cleared | nothing yet |
| `OPAQUE` | the first liquid pass is about to draw (`OnLiquidRender`) | terrain, map objects, opaque models |
| `COMPLETE` | the world is drawn (`OnWorldSceneEnd`, `OnWorldRenderEnd`) | everything that writes depth |

The normals are made once a frame, at the first of: the first liquid pass, the end of the world, or the first
`GetNormalTexture` after the opaque world is in. An effect that draws under the water reads them in
`OnLiquidRender` and gets the normals of the opaque world.

While the world is drawn the depth texture **is** the bound depth buffer: sample it with depth writes off. It is
taken off the device by this extension's `OnWorldRenderEnd` handler: an extension whose handler runs before it may still
find it bound there; reading it with depth writes off is harmless. Handler order follows load order: an extension that must
see the scene in `OnLiquidRender` should call `CaptureNormals()` or `GetFrame` itself rather than assume this
extension ran first (the depth is cleared and bound at the start of the world, long before).

### How the depth gets there

The client draws the world into the back buffer with its own depth surface. At the start of the world pass
the extension binds an INTZ surface of the same size as the depth buffer of the device and clears it to 1; at
`OnWorldRenderEnd` it gives the client's surface back. The client also keeps a pointer to its default depth
surface and binds it again after each render-to-texture pass (shadows, the full-screen effects): the extension points
that pointer (`CGxDeviceD3d::m_defDepthSurface`) at the INTZ surface while the world is drawn, so those
returns land on it too. It only does so when the pointer holds the surface the device reports as bound, which also proves
the offset; otherwise it is left alone and the log says so.

The client releases that pointer itself, in `CGxDeviceD3d::IReleaseD3dResources`, before it resets the device (at the
start of a frame after a lost one, from `ISceneBegin`, which the loading screen reaches during a file read of the world
pass; or on a resize) and before it destroys it. `OnDeviceLost` only comes later, from the `Reset` call itself. So the
extension intercepts that function: before it runs, the pointer and the device get the client's surface back and every
resource of the extension is released; the targets are made again after the next successful reset, or for the next
device. The log says each time what it found there (below).

The normal pass saves the device's state in a state block (the client's device is a pure device: states cannot be
read back, only blocks restored), binds no depth buffer, draws one quad into the normal target, and applies the block:
the client's cached state is exactly what it was.

### The occlusion

`wxl.scene.occlusion` answers one question: is this world box surely hidden? It knows nothing of maps or models; the
consumers say what the occluders are and when they are drawn.

```cpp
#include "api/SceneOcclusion.hpp"   // a copy of this header and of SceneOcclusionApi.h

Service<SceneOcclusion> occlusion;

// Once the camera of the frame is on the device, before the first test:
occlusion->BeginFrame(view, projection);           // view: the world into view space; projection: as given to D3D9
if (occlusion->Hidden(boxMin, boxMax, channel, key)) { /* leave it out of the frame */ }
// When the depth buffer holds this frame's occluders (and nothing that moves), once a frame:
occlusion->Capture(view, projection, movingBoxes, movingCount);
```

| Function | What it does |
|---|---|
| `BeginFrame(view, projection)` | Builds this frame's occlusion from the newest snapshot the GPU handed back (the first call of a frame; later calls with the same camera do nothing). 1 when boxes can be tested. |
| `TestBox(min, max, channel, key)` | 1 when the box is surely hidden; 0 when it may be seen, reaches the near plane, is off the screen, or nothing is known. A `key` other than 0 asks for the answer 1 to be checked. |
| `Capture(view, projection, exclude, count)` | The depth holds this frame's occluders: the queries of this frame's hidden boxes are drawn against it, then its blocks are made and their copy ordered. `exclude` lists boxes drawn among the occluders that may move or be seen through: they occlude nothing. |
| `TakeMissed(channel, keys, capacity)` | The keys of hidden boxes their query found seen. |
| `GetStats(out, 0)` | The state, the CPU times, the snapshot's age, what is pending, per channel the boxes tested, hidden, checked and missed, the GPU timers. |
| `DebugBox(min, max, argb)` | A box drawn over the world at its end, this frame. |
| `GpuTimerBegin(slot)`, `GpuTimerEnd(slot)` | GPU timestamps around a part of the frame (4 slots), read back without waiting. |

How it answers, and why nothing seen is called hidden:

1. **The snapshot.** At `Capture`, one pass reads the INTZ depth of the world's viewport and writes, for each block of
   8 x 8 pixels, the nearest and the farthest view depth (`programs/Occlusion.hlsl`, a port of `BlockOf`). A block is
   one surface when every depth lies within 0.25 yards + 2 % of the surface its four corners span in 1/z (a plane's 1/z
   is affine on the screen); otherwise its near depth is negated: it occludes nothing. A block with the sky in it
   occludes nothing.
2. **The copy, never waited for.** The 224 x 126 blocks of a 1792 x 1008 screen (225 KB) are copied with
   `GetRenderTargetData` into one of three system-memory surfaces, followed by an event query; the surface is read only
   once `GetData` (no flush) says the event is done, typically one to three frames later. Measured on an AMD Radeon
   (integrated): ordering the copy takes the CPU 8 microseconds.
3. **Moved into the current camera.** Each block that is one surface, and not beside a jump to its neighbours, is put
   at its far depth on its centre ray, taken through the world into the current camera, and pushed back by its spread
   times the ray's length (the surface lies somewhere between its near and its far depth). A block whose spread could
   put it more than half a block off, seen from where the camera moved to, is left out. What the camera uncovered since
   the snapshot is where no block lands: no occluder. A texel occludes only when it and its eight neighbours were
   landed on, at the farthest of the nine (half a block of misplacement cannot uncover anything). A pyramid of the
   farthest depths follows.
4. **The test.** The box's eight corners are projected; one at the near plane or behind the camera, and the box is not
   hidden. At the coarsest level where its screen rectangle spans four texels a side, every texel must hold an occluder
   in front of the box's nearest corner.
5. **What is not known.** No snapshot, one older than eight world passes, a camera that moved more than 40 yards since
   (a teleport), a new map (`OnWorldEnter`, `OnWorldLeave`), a lost device: nothing is hidden.
6. **The check.** Up to `OcclusionVerify` boxes called hidden a frame (taking turns) are drawn as occlusion queries
   against the depth of that very frame, at full resolution, read back frames later without waiting. A box with a pixel
   drawn is a miss: counted, and its key handed back so the consumer draws it for a while.

The CPU cost, measured on the test machine (Ryzen 9 9950X): the build of a 224 x 126 occlusion about 0.4 to 0.8 ms, a
box test 0.05 microseconds, a capture 0.03 ms once its objects are made. The consumers log what they leave out.

What it cannot see: an occluder that moved between the snapshot and the frame (a consumer excludes what may move), a
surface the occluders' extension drew blended over what is behind it (excluded the same way), and a gap narrower than a
block that opened at the edge of an occluder between two snapshots. The check counts what slips through.

### What it does not do

- **No multisampled back buffer** unless `TryMultisampled` ([above](#multisampling)).
- **No fallback without INTZ.** A depth-only pass drawn by the extension would need the client's draw calls (every
  vertex program of every extension); the service answers that nothing is available instead.
- **No stencil.** INTZ has none; the client's world pass uses none.
- **The depth holds what the client writes.** Transparent surfaces and liquids mostly do not write depth, so they are
  not in it.
- **The projection and the viewport are read from the engine's device record** when the world is at the opaque and the
  complete stage; a world drawn with an orthographic projection has none, and the service says it is not valid.

```
src/
  Module.cpp          the extension and its events
  Runtime.cpp         what each event does to the targets; the service's answers
  SceneSettings.hpp   the settings
  OcclusionRuntime.cpp  the occlusion's frame: snapshots, the buffer of the frame, the tests, the check, the counters
  scene/              the depth maths and the life of the targets (no device, tested alone)
  occlusion/          the occlusion's maths: the camera, the blocks, the reprojection, the box test, the verifier
  gpu/                the Direct3D 9 side: INTZ, the normal pass, the debug views, the depth swap; the occlusion's
                      blocks, copies, queries, debug boxes and timestamps
  api/                the service: the C table, the C++ side
programs/             the HLSL (compiled by fxc at build time, embedded)
tests/                the unit tests and the real-device test
```

## ⚡ Build from source

An x86 (Win32) DLL, against an installed [WarcraftXL SDK](https://github.com/WarcraftXL/wxl-sdk) 1.3
(`find_package(WarcraftXL 1.3)`), with Visual Studio and the Windows SDK (`fxc.exe` compiles the programs):

```sh
cmake -S . -B build -A Win32 -DCMAKE_PREFIX_PATH=<sdk prefix>
cmake --build build --config Release
ctest --test-dir build -C Release
```

The result is `build/Extensions/wxl-modern-scene/`; `-DCLIENT_PATH=<client folder>` copies it into a client after each
build, and `cmake --install build --prefix <client>` puts it in `<client>/Extensions/wxl-modern-scene/`.

The tests:

- `wxl-modern-scene-load` loads the DLL in the SDK's fake host and checks its log line;
- `wxl-modern-scene-depth-test` linearises depths (round trips from 0.5 to 900 yards, reduced viewport ranges, the sky,
  matrices it must refuse) and rebuilds normals from made-up depths: a wall facing the camera, a floor, a tilted
  wall, a sphere, a step between two walls (the pixels at the edge keep their own wall's normal), the sky, the borders;
- `wxl-modern-scene-lifecycle-test` follows the targets through a lost device (nothing alive, nothing made while it is
  lost), a reset (made again for the new size), a resize, a multisampled back buffer, a refused creation (three tries,
  then left alone), switching off and on;
- `wxl-modern-scene-programs-built` checks the four programs fxc made;
- `wxl-modern-scene-occlusion-test` holds the occlusion to its rule on made-up worlds of solid boxes ray cast at full
  resolution: a still camera, cameras that strafe past a pillar, walk forward and back, turn fast, rise, slide along a
  wall, zoom, with snapshots one to four frames old, and 2,400 random boxes under 40 random camera moves: no box seen in
  the current frame is called hidden (and the boxes behind the walls are); a snapshot too old, a teleport, the sky, a
  moving occluder left out; the verifier's bookkeeping on a stand-in device;
- `wxl-modern-scene-occlusion-gpu-test` runs the GPU side on a real device (skipped without one): the blocks the GPU
  makes from an INTZ depth equal `BlockOf`'s on the same depths, the copy is ordered without waiting and read once its
  event is done, the queries count the pixels of a box behind a wall (none) and in front of it, the timestamps read
  back, every state the passes set is back after them (on a device that reads its states back), a Reset succeeds
  (`WXL_ADAPTER` picks another adapter);
- `wxl-modern-scene-gpu-test` runs on a real hardware Direct3D 9 device (skipped without one): INTZ is offered, two
  walls are drawn into the INTZ surface, the normal pass reads them (the normals read back within 0.002 rad of the
  planes), the device's targets are as they were afterwards, a `Reset` succeeds with the targets released and the targets
  come back at the new size, the client's own release in the middle of the world (its default-depth pointer holding
  the INTZ surface) finds its own surface there and its `Reset` succeeds, and 2x, 4x and 8x multisampling are tried.

## 🩺 Troubleshooting

wxl-modern-scene's lines are in `Logs\wxl-core.log`, tagged `wxl-modern-scene`.

| Symptom | Look at |
|---|---|
| `scene: unavailable, the client draws with Nx multisampling` | `gxMultisample` is above 1: see [Multisampling](#multisampling) |
| `scene: no INTZ on <adapter>` | the driver offers no readable depth surface; there is no fallback |
| `INTZ ... could not be created` | video memory; the scene is tried three times for a size, then left alone until the size or the device changes |
| `the engine's default-depth pointer was not found at the expected offset` | the client's device record is not the one the offset belongs to; the scene still works, but a depth returned after a render-to-texture pass is the client's own |
| The debug view is empty | the scene is not available (above), or `Enabled` is off |
| The game stays on the loading screen or a black screen after a lost device | the lines `scene: the client releases its device resources (...)`, `scene: the client's release returned (...)` and `scene: Reset begins (...)`, written the first eight times and then at each power of two: each release should be followed by its return, then by a `Reset`. A release with no return line, or releases whose count climbs while `Reset reached the core` does not, mean the client never got to its `Reset`; the next line lists the client's return addresses on the stack at that moment |
| `occlusion: unavailable on this device (...)` | the device lacks a G32R32F target, event or occlusion queries: every box is drawn |
| a consumer's occlusion line says nothing is known | no snapshot yet (`Capture` not called: the consumer that draws the occluders is missing), or the scene is unavailable |

## 📄 License

Released under the **GNU General Public License v3.0 or later** - see [LICENSE](LICENSE).
