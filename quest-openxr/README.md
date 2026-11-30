# MiniVR Quest — Meta Quest 3

Отдельное нативное приложение для Meta Quest 3. Не использует WebView, Unity или Unreal.
Стек: C++17, Android NDK, OpenXR, OpenGL ES 3.0.

## Первый этап
- Отдельная Android NativeActivity с OpenXR immersive intent.
- Khronos OpenXR Android Loader 1.1.53 (Meta documents loader 1.0.34+; current Meta OpenXR SDK release is 1.1.53).
- ARM64 only.
- OpenXR instance/session/swapchain lifecycle and stereo view rendering bootstrap.
- CI build and APK artifact.

## Дальнейшие этапы
1. Получить опубликованные панорамы и экскурсии через `/api/mobile.php`, добавить VR-каталог и контроллерную навигацию.
2. Панорамный рендерер: equirectangular 360/180/flat, SBS/TB, тайлы, кэш.
3. Импорт настроек MiniVR: карты глубины и параллакс, эффекты воды/частиц/растительности, seam-safe auto rotation.
4. Музыка, аудиоточки, экскурсионные переходы, офлайн-кэш.
5. Quest 3 passthrough, hand tracking и пространственные функции — отдельными опциональными модулями.

## Сборка
Откройте папку `quest-openxr` в Android Studio с Android SDK 35, NDK и CMake 3.22.1.
CI выполняет Gradle assembleDebug и публикует APK.

## Устройство
Нужен Meta Quest 3 с включённым Developer Mode для sideload установки.
Первый bootstrap APK предназначен для проверки OpenXR lifecycle на реальном шлеме;
это ещё не готовый просмотрщик панорам.
