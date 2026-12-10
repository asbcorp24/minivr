# MiniVR TV
Separate Android TV / Google TV application (`ru.specdpo.minivr.tv`).
Android 8.0+, OpenGL ES 2.0, no WebView. Clone the entire repository: the build
shares renderer, cache, API, classroom, effects and audio sources/resources with
`../android-native`; the activity and menu UI are TV-specific.
## Build
From this directory, with JDK 17, Android SDK 35 and Gradle 8.11.1:
```sh
gradle :app:assembleDebug :app:testDebugUnitTest
adb install -r app/build/outputs/apk/debug/app-debug.apk
```
The TV launcher exposes MiniVR TV. GitHub Actions uploads MiniVR-TV-debug.
## Remote
- D-pad: rotate the panorama; hold to continue.
- OK or Menu: open controls; OK selects the focused item in menus.
- Back: return to catalog; Back closes open dialogs.
- Media next/previous: switch scenes; play/pause: narration.
- Zoom: controls menu (or +/- if supported by the remote).
- Catalog: two-column cards, search, category tabs, refresh.
- Groups: sign in only to join teacher-led sessions; teacher view and voice are supported by the shared code. Cardboard commands are ignored on TV.
- Hide interface: full-screen viewing; press OK to restore the controls.
- Downloaded tours, music, scene descriptions and 3D effects use the shared native implementation.
No physical TV validation yet; check D-pad focus, GPU effects, audio, and offline operation on target hardware.
