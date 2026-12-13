# MiniVR Desktop native (initial implementation)

C++20 / Qt 6 / OpenGL 3.3, no WebEngine. Windows and Linux source build. Deploy public/api/desktop-session.php first. Uses existing public catalogue and classroom API with in-memory session cookies; teacher/student credentials must match the selected role. Double-click catalogue items. Mouse drag and wheel change direction and zoom. Teacher can assign a tour, start/pause/stop, change scenes and send/release view direction. Student polls classroom state. Initial stereo display uses the left eye only. Audio uses Qt Multimedia. No administration.

Build with Qt 6.7+ (Widgets, OpenGL, Network, Multimedia), CMake 3.24+, C++20 compiler:
```
cmake -S desktop-native -B build-desktop -DCMAKE_PREFIX_PATH=<Qt installation>
cmake --build build-desktop --config Release
```
Windows CI packages the executable and Qt runtime as a portable folder. Keep the full folder.

Limitations: initial version, no depth parallax/ray marching, tiles, 3D objects, classroom ink/voice, group creation, offline cache/ZIP, hotspot overlay or OpenXR desktop yet. No physical device/production test. Scene images are downloaded from the configured HTTPS server only. Current rendering uses full images and a single eye for stereo.
