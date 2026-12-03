# MiniVR Quest — Meta Quest 3

Отдельное нативное приложение для Meta Quest 3. Не использует WebView, Unity или Unreal.
Стек: C++17, Android NDK, OpenXR, OpenGL ES 3.0.

## Первый этап
- Отдельная Android NativeActivity с OpenXR immersive intent.
- Khronos OpenXR Android Loader 1.1.53 (Meta documents loader 1.0.34+; current Meta OpenXR SDK release is 1.1.53).
- ARM64 only.
- OpenXR instance/session/swapchain lifecycle and stereo view rendering.
- Initial native equirectangular 360° mono renderer: both eye views are rendered from the same published panorama texture using each eye's OpenXR pose and FOV.
- HTTPS bridge to the existing `/api/mobile.php`: reads published mono 360° panoramas, downloads and caches JPEG files in the app cache. It rejects non-2:1 or unsupported projections instead of displaying them stretched.
- Native in-headset catalogue overlay: right controller **B** opens/closes it; left stick up/down switches between panoramas and excursions; right stick left/right browses; right trigger opens the highlighted item.
- Right controller aim pose is projected onto the in-headset panel and shown as a cyan pointer ring.
- Excursion selection loads its configured start scene; while viewing a tour, right stick left/right steps through the tour's ordered scenes.
- Native depth-map path: reads `effects.parallaxEnabled` and `effects.parallaxDepth` from the existing mobile API and caches the existing MiniVR depth map without regenerating it. Depth maps are retained up to 2048×1024 (aspect-preserving) instead of being reduced to 256×128.
- First geometric parallax pass: a 128×72 tessellated view patch is displaced along spherical rays using depth samples in the vertex shader. Each eye's OpenXR pose and translation are applied before projecting the displaced surface into that eye's frustum. This replaces the former screen-space UV offset approximation.
- `depthStrength` is currently a native renderer constant (`1.25` scene units); scenes without an enabled/saved depth map use a fixed-radius spherical surface and retain ordinary 360° viewing.
- CI build and APK artifact.

## Дальнейшие этапы
1. Завершить полноценную экскурсионную навигацию по hotspot-переходам, аудиоточкам и guided points.
2. Панорамный рендерер: equirectangular 360/180/flat, SBS/TB, тайлы и приоритетная загрузка видимых тайлов.
3. Улучшить геометрический depth renderer: разрывы сетки по границам объектов, multi-layer depth, disocclusion fill, runtime control for depth strength; подключить эффекты воды/частиц/растительности.
4. Музыка, аудиоточки, экскурсионные переходы, офлайн-кэш.
5. Quest 3 passthrough, hand tracking и пространственные функции — отдельными опциональными модулями.

## Сборка
Откройте папку `quest-openxr` в Android Studio с Android SDK 35, NDK и CMake 3.22.1.
CI выполняет Gradle assembleDebug и публикует APK.

## Управление
- Правый **B** — открыть/закрыть каталог.
- Левый thumbstick вверх/вниз — переключить каталог панорам / экскурсий.
- Правый thumbstick влево/вправо — листать каталог; если открыта экскурсия — перейти к предыдущей/следующей сцене.
- Правый trigger — открыть выбранную панораму или экскурсию.
- Указатель правого контроллера — позиция на VR-панели.
- Поворот головы — обзор панорамы.

## Устройство
Нужен Meta Quest 3 с включённым Developer Mode для sideload установки.
Текущий этап — ранний нативный просмотрщик. Геометрический параллакс теперь использует tessellated spherical depth surface, но ещё не содержит разрывов сетки по маскам объектов, multi-layer disocclusion fill или подтверждённой проверки на физическом Quest 3. Экскурсионные hotspot-переходы и аудио ещё не подключены.
