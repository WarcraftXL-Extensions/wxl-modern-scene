# wxl-modern-scene

A [WarcraftXL](https://github.com/WarcraftXL/wxl-core) extension for the 3.3.5a client (12340): a DLL the core loads
that makes the world's depth and view-space normals readable as textures every frame, tells which world boxes are
surely hidden, publishes the world's fog state, reads the lights of a retail map's light file, and draws the passes that
act on the whole image (colour grading, ambient occlusion, sun shafts). Other extensions use what it makes
through four services, `wxl.scene`, `wxl.scene.occlusion`, `wxl.scene.fog` and `wxl.maplight`, declared in the SDK (`wxl/Scene.hpp`,
`wxl/SceneOcclusion.hpp`, `wxl/SceneFog.hpp`, `wxl/MapLight.hpp`).

## Build

An x86 (Win32) DLL against the WarcraftXL SDK 1.2. From Linux, with the SDK's mingw-w64 toolchain:

```sh
./build.sh --sdk <sdk prefix> --test
```

From Windows, with Visual Studio:

```sh
cmake -S . -B build -A Win32 -DCMAKE_PREFIX_PATH=<sdk prefix>
cmake --build build --config Release
ctest --test-dir build -C Release
```

The shaders in `programs/` are compiled when the game starts: no shader compiler is needed to build.

## Documentation

In the WarcraftXL documentation, `extensions/wxl-modern-scene/`: install, settings, the services, the occlusion, the fog
state (`fog-state.md`), the map lights (`map-lights.md`), the post effects (`post-effects.md`), build and tests,
troubleshooting.

## License

GNU General Public License v3.0 or later, see [LICENSE](LICENSE).
