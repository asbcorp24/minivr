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
- Native depth-map path: reads `effects.parallaxEnabled` and `effects.parallaxDepth` from the existing mobile API, downloads/caches the 256×128 depth map, and applies head-translation-aware UV reprojection in the OpenGL ES panorama shader. Scenes without a saved depth map remain in regular 360° mode.
- CI build and APK artifact.

## Дальнейшие этапы
1. Завершить полноценную экскурсионную навигацию по hotspot-переходам, аудиоточкам и guided points.
2. Панорамный рендерер: equirectangular 360/180/flat, SBS/TB, тайлы и приоритетная загрузка видимых тайлов.
3. Улучшить depth reprojection до сферической геометрии с дисокклюзией и контролем артефактов; подключить эффекты воды/частиц/растительности.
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
Текущий этап — ранний нативный просмотрщик. Карты глубины пока используют лёгкую UV-reprojection аппроксимацию, а не полноценную сферическую геометрию; экскурсионные hotspot-переходы и аудио ещё не подключены.
