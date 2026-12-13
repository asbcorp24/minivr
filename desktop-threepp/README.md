# MiniVR ThreePP experiment

Standalone native OpenGL benchmark, not a replacement for the production desktop application. Requires Qt 6.7+ Core/Gui, MSVC C++20, CMake, Git. The first configure fetches the pinned threepp revision. No WebView.

From the repository root in a VS developer prompt (adjust Qt path):

```bat
cmake -S desktop-threepp -B build-threepp -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.7.3/msvc2019_64
cmake --build build-threepp --config Release --parallel
build-threepp\Release\MiniVRThreePP.exe panorama.jpg depth.png
```

Pass a local effects JSON object as the third argument to use saved layer thresholds and strength. Optional fourth argument --uncapped disables VSync. Use the same panorama, depth map, window size, FOV and monitor for comparisons. Space switches between a single sphere and layered meshes; R toggles repeatable 15 degrees/s rotation. Left mouse drag rotates, wheel zooms, Escape closes. FPS and frame interval are printed to the console every second. During manual rotation the layered test retains all meshes, with camera translation disabled.

Uses the native layer-depth.h preparation and content-addressed cache. This prototype renders prepared RGBA textures rather than the production shared high-resolution tile shader. It does not yet integrate tours, audio, HTTP caching, classroom controls, motion masks or the Qt window. Layered textures are limited to 2048 wide, so FPS is not a strict same-quality comparison with the production renderer. Do not infer a performance advantage from this test alone. Build and GPU verification are pending.
