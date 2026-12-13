# MiniVR Desktop native (initial implementation)

C++20 / Qt 6 / OpenGL 3.3, no WebEngine. Windows and Linux source build. Deploy public/api/desktop-session.php first. Uses existing public catalogue and classroom API with in-memory session cookies; teacher/student credentials must match the selected role. Double-click catalogue items. Mouse drag and wheel change direction and zoom. Teacher can assign a tour, start/pause/stop, change scenes and send/release view direction. Student polls classroom state. Initial stereo display uses the left eye only. Audio uses Qt Multimedia. No administration.

Build with Qt 6.7+ (Widgets, OpenGL, Network, Multimedia), CMake 3.24+, C++20 compiler:
```
cmake -S desktop-native -B build-desktop -DCMAKE_PREFIX_PATH=<Qt installation>
cmake --build build-desktop --config Release
```
Windows CI packages the executable and Qt runtime as a portable folder. Keep the full folder.

Limitations: initial version, no adaptive multilayer occlusion fill, tiles, 3D objects, classroom ink/voice, group creation, offline cache/ZIP, hotspot overlay or OpenXR desktop yet. No physical device/production test. Scene images are downloaded from the configured HTTPS server only. Current rendering uses full images and a single eye for stereo.

## GPU depth and motion
Choose 3D off, 12-level parallax or Ray Marching in the toolbar. The default approximates a quantized radial depth field with four iterations; it is not the website's independent occlusion-filled mesh stack. Ray Marching uses up to 48 steps and six binary refinements. Both use the server depth map (white near, black far) and respond to mouse movement. Water and foliage animate only inside existing alpha masks and respect explicit effect flags and strengths. Missing maps fall back to ordinary viewing. Mono 360 only; stereo and 180 remain unchanged. Full visual parity, shader runtime verification on actual GPUs, and performance measurements are pending.

## Atmospheric effects
Legacy particles (rain, snow, leaves, insects, dust, birds, bubbles) use bounded procedural GL point sprites in world coordinates. The fog, stars, day/night tint and directional glow are approximate shader implementations respecting the existing scene settings. Fireflies use the insect sprite fallback. These are not identical to the website's textured sprites, multiple emitters, shadowing, sky masks or volumetric light beams. No particle occlusion by scene depth yet. Actual GPU runtime verification is pending.

## Local Windows build
Install Visual Studio 2022 Desktop development with C++, Windows SDK, CMake 3.24+, and Qt 6.7+ MSVC 2022 64-bit with Qt Multimedia. Run `build.bat` or `build.bat "C:\Qt\6.8.3\msvc2022_64"`. The script searches C:\Qt automatically, configures and compiles Release x64, and deploys Qt DLLs/plugins into `dist/MiniVR/`. Keep the entire folder. No Python or browser engine required. Delete `build-windows` before changing Qt kits.

WebP requires the Qt Image Formats add-on for the selected Qt kit (MaintenanceTool). Windows packaging must contain imageformats/qwebp.dll. The build script and CI run a WebP encode/decode self-test before reporting success. The diagnostic journal lists available image formats.
