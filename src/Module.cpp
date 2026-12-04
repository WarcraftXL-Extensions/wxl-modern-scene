// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-modern-scene: the world's depth and view-space normals, readable as textures every frame, for every extension.
// Entry point: settings, the compile of the programs before the device exists, the render events, the end of the client's
// map object groups pass (where the occluders' depth is taken), the client's release of its device resources, the wxl.scene
// service, the light feed, the fog state, the map lights, the passes that act on the whole image.

#include "FogSettings.settings.hpp"
#include "LightSettings.settings.hpp"
#include "MapLightSettings.settings.hpp"
#include "OcclusionRuntime.hpp"
#include "Runtime.hpp"
#include "SceneSettings.settings.hpp"
#include "api/Service.hpp"
#include "fog/FogFrame.hpp"
#include "gpu/Programs.hpp"
#include "light/LightFeed.hpp"
#include "maplight/MapLightFrame.hpp"
#include "maplight/MapLightSelect.hpp"
#include "post/PostFrame.hpp"
#include "post/PostSettings.settings.hpp"

#include <wxl/CoreServices.hpp>
#include <wxl/Intercept.hpp>
#include <wxl/offsets/CGxDeviceD3d.hpp>
#include <wxl/offsets/CWorldScene.hpp>
#include <wxl/wxl.hpp>

using namespace wxl;

namespace dev = wxl::offsets::CGxDeviceD3d;
namespace worldscene = wxl::offsets::CWorldScene;

class SceneExtension : public Extension
{
    Settings<SceneSettings>    settings;
    Settings<LightSettings>    lightSettings;
    Settings<FogSettings>      fogSettings;
    Settings<MapLightSettings> mapLightSettings;
    Settings<PostSettings>     postSettings;
    scene::light::Feed         lightFeed;
    scene::maplight::Hooks     mapLightHooks;
    Interception               releasing;
    Interception               released;
    Interception               mapObjectsDrawn;
    Listener                   worldFrame;
    Listener                   postFollow;
    Listener                   postLiquid;
    Listener                   postWorldEnd;

    void OnStart() override
    {
        settings.Start();
        scene::Runtime& runtime = scene::Runtime::Get();
        runtime.SetSettings(&settings.Values());
        scene::OcclusionRuntime::Get().SetSettings(&settings.Values());
        lightSettings.Start();

        // The engine stage loads before the client makes its device: the programs are compiled to bytecode here. A
        // failed compile is logged and puts the scene in its FAILED status; the game goes on.
        scene::Programs::Get().Compile();

        // The client releases its device resources itself before it resets the device (ISceneBegin after a lost
        // device, DeviceWM on a resize) or destroys it, and OnDeviceLost only comes later, from the Reset: the
        // engine's default-depth pointer, which holds the INTZ surface while the world is drawn, must be its own
        // again before the client releases it.
        releasing = Intercept<dev::IReleaseD3dResourcesFn, dev::IReleaseD3dResources>().Before(
            [](auto& call) { scene::Runtime::Get().ClientReleasing(call.template Arg<0>(), call.template Arg<2>()); });
        released = Intercept<dev::IReleaseD3dResourcesFn, dev::IReleaseD3dResources>().After(
            [](auto&) { scene::Runtime::Get().ClientReleased(); });
        if (!releasing || !released)
            Log::Warn("CGxDeviceD3d::IReleaseD3dResources could not be intercepted: the scene is released at the "
                      "client's Reset only (OnDeviceLost)");

        // The depth holds the terrain and the map objects, and nothing else, when the client's map object groups pass
        // returns: the occlusion takes its snapshot there (while a consumer tests boxes), once a frame.
        mapObjectsDrawn = Intercept<worldscene::RenderMapObjDefGroupsFn, worldscene::RenderMapObjDefGroups>().After(
            [](auto&) { scene::OcclusionRuntime::Get().MapObjectsDrawn(); });
        if (!mapObjectsDrawn)
            Log::Warn("CWorldScene::RenderMapObjDefGroups could not be intercepted: no occlusion snapshot is taken");

        // The light feed follows three client functions of the day and night code; the retail rows it reads are joined to
        // the client's tables by wxl-db2.
        lightFeed.Start(&lightSettings.Values());

        // The fog state is made at the start of each world frame from the light state at the camera (wxl.light), and read
        // by the draws that follow the fog through wxl.scene.fog.
        fogSettings.Start();
        scene::fog::Start(&fogSettings.Values());

        // The map lights: the map's light file read when the world enters a map, its lights given to the client's draws after the
        // client's own selection and to the draws of the extensions that read them through wxl.maplight.
        mapLightSettings.Start();
        scene::maplight::Start(&mapLightSettings.Values());
        mapLightHooks.Start();

        // The passes that act on the whole image: the colour grading's programs compiled here too (a failed compile is
        // logged and leaves the grading off). The ambient occlusion runs at the second liquid pass before the other
        // extensions' handlers of the event (the height fog and the water are drawn there), the sun shafts and the colour
        // grading at the world's end after theirs (the fog's and the water's ends), before the interface. Changed() is
        // raised for every setting of the extension: the passes take theirs again.
        // The fog's state and the map's lights of this frame, before any other extension's world pass reads them.
        worldFrame = On<WorldRender>(
            [](const WorldRenderArgs&) {
                scene::fog::WorldFrame();
                scene::maplight::WorldFrame();
            },
            priority::First);

        postSettings.Start();
        scene::post::Start(&postSettings.Values());
        postFollow   = On(postSettings.Changed(), [](const auto&) { scene::post::Follow(); });
        postLiquid   = On<LiquidRender>([](const LiquidRenderArgs& pass) { scene::post::LiquidRender(pass.passType); },
                                        priority::First);
        postWorldEnd = On<WorldRenderEnd>([](const WorldRenderEndArgs& end) { scene::post::WorldRenderEnd(end.device); },
                                          priority::Last);

        if (!scene::service::Publish()) Log::Warn("the wxl.scene service could not be published");
        if (!scene::service::PublishOcclusion()) Log::Warn("the wxl.scene.occlusion service could not be published");
        else Log::Info("service wxl.scene.occlusion v{} published{}", WXL_SCENE_OCCLUSION_API_VERSION,
                       settings->Occlusion ? "" : "; switched off by the Occlusion setting");
        if (!scene::service::PublishFog()) Log::Warn("the wxl.scene.fog service could not be published");
        else Log::Info("service wxl.scene.fog v{} published; the state is computed at the start of each world frame",
                       WXL_SCENE_FOG_API_VERSION);
        if (!scene::service::PublishMapLight()) Log::Warn("the wxl.maplight service could not be published");
        else Log::Info("service wxl.maplight v{} published; the map's lights are read when the world enters a map",
                       WXL_MAP_LIGHT_API_VERSION);
        Log::Info("service wxl.scene v{} published; {}", WXL_SCENE_API_VERSION,
                  settings->Enabled ? "the depth is captured from the first world pass" : "switched off by the Enabled setting");
        // The device is probed, and the line saying how the depth is made is written, at the first frame that has one.
    }

    void OnFrame(void* device) override { scene::Runtime::Get().OnDevice(device); }
    void OnWorldRender(void* device) override
    {
        scene::Runtime::Get().WorldRender(device);
        scene::OcclusionRuntime::Get().WorldRender(device);
        scene::post::WorldRender();
    }
    void OnLiquidRender(const LiquidRenderArgs&) override { scene::Runtime::Get().LiquidRender(); }
    void OnWorldSceneEnd(void*, void*) override { scene::Runtime::Get().WorldSceneEnd(); }
    void OnWorldRenderEnd(void* device) override
    {
        scene::OcclusionRuntime::Get().WorldRenderEnd();
        scene::Runtime::Get().WorldRenderEnd(device);
    }
    void OnEndScene(void*) override { scene::Runtime::Get().FrameEnd(); }
    void OnDeviceLost(void*, void* params) override
    {
        scene::OcclusionRuntime::Get().DeviceLost();
        scene::Runtime::Get().DeviceLost(params);
        scene::post::DeviceLost();
    }
    void OnWorldEnter(MapId) override { scene::OcclusionRuntime::Get().WorldChanged(); }
    void OnWorldLeave(MapId) override
    {
        scene::OcclusionRuntime::Get().WorldChanged();
        scene::maplight::WorldLeave();
    }
    void OnDeviceReset(void*, void*) override { scene::Runtime::Get().DeviceReset(); }
};

Export<SceneExtension> extension;
