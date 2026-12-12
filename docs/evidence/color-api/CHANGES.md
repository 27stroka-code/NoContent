# Color API v0 — аудит и изменения

## Аудит перед реализацией

Материалы уже используют linear RGB, а старые legacy-лампы — encoded RGB;
cd-лампы используют linear RGB. Старые массивы нельзя переопределять.
Публичного общего цветового модуля не было. Часть CPU и PBR paths использовали
приближение gamma 2.2. Цветовые изображения хранятся в UNORM; normal/MR/occlusion
должны оставаться data textures. Surface SDK работает поверх общих PBR baseline.
Для решения достаточно независимой библиотеки и общих адаптеров NoContent.
Исходники Doriax и сторонние shaderpacks не редактировались.

## Добавленные файлы

- src/color/Color.h, Color.cpp — C++17 математика, типы и пространства.
- src/color/LuaColor.h, LuaColor.cpp — ленивый nc.color, проверка входа,
  конструкторы/преобразования, gradient/animation, ошибки nil,error.
- tests/color_tests.cpp — контрольные значения и интеграционные проверки.
- assets/shaders/color/transfer.glsl — общий IEC RGB transfer, alpha не меняется.
- tools/build_color_pipeline.py — проверяемый overlay fragment-программ.
- tools/test_color_gpu.py, test_color_native.py — GPU readback и собственные
  изолированные сессии GL/VK, без OS input и захвата чужих окон.
- mods/color_api_demo/manifest.json, client/main.lua, server/prefabs.json,
  server/worlds.json, ui/hud.json, README.md — независимая студия.
- tools/Start-ColorStudio.ps1, color-studio-session.json,
  «Запустить Color Studio.cmd» — отдельный профиль запуска.
- docs/COLOR_API.md, docs/evidence/color-api/ — контракт и доказательства.

## Изменённые файлы

- cmake/CoreTargets.cmake — nc_core/nc_client и nc_color_api CTest.
- src/client/ClientBridge.h, ClientBridge.cpp — nc.color, lighting.set_color,
  color_space в дескрипторах, typed particle colors. Для сохранения лимита
  минимального Lua VM исходные 11 callback-функций регистрируются без upvalues;
  лимиты памяти, команд, владения и capabilities не повышались.
- src/materials/LuaMaterials.cpp — typed base/emission, alpha и overrides;
  прежние массивы остаются linear, физические поля сохраняются.
- src/lighting/LightRegistry.h — явная метка linearColor.
- src/session/LightingJson.cpp — сериализация color_space, старые saves совместимы.
- src/lighting/ColorPipeline.h — единый CPU IEC transfer.
- src/doriax/Presentation.cpp, MaterialRenderer.cpp, WorldTextureCapture.cpp,
  WorldRegions.cpp, ParticleEffects.cpp — единое декодирование цветовых данных,
  linear/HDR лампы без повторной gamma; data textures не меняются.
- mods/lighting_tools/client/main.lua — экспорт и отображение color_space.
- assets/shaders/mesh_*.sdat — 218 программ; полный список в shader-receipt.json.
  Меняются transfer-функции и decode emissive texture. ABI, vertex programs,
  tone mapping, depth и data samplers сохранены.
- NoContent-build/hdr-shaders/build-state.json — локальный build-state после overlay,
  не часть переносимой игры; оригинал сохранён в backup.

## Реализованная поверхность API

Пространства: sRGB, linear RGB, HSV, HSL, OKLab, OKLCH.
Lua: hex/rgb/rgba/srgb/linear/hsv/hsl/oklab/oklch/temperature;
to_srgb/to_linear/to_hsv/to_hsl/to_oklab/to_oklch;
mix/lerp/clamp/premultiply/unpremultiply/channels/gradient/animation.
Есть straight/premultiplied interpolation, четыре hue path, частные копии stops,
loop/ping-pong; нет скрытых clocks или scene handles внутри Color API.

Materials Lib принимает typed color, приводит один раз к linear, обрабатывает
alpha через существующий opacity и сохраняет физические параметры.
Lighting API меняет только цвет существующего handle; сохраняет intensity,
units/range/flags/attachment, поддерживает HDR и Kelvin, сериализует пространство.
Surface SDK получает linear; тот же transfer используется GL/VK и CPU GI capture.
Новый baseline fingerprint требует пересборки пользовательских shader packages.
Демо использует только публичные API. Это рабочая сцена, а не имитация интерфейса.

Установка и SHA256 каждого файла: installation.json.
Результаты, ограничения и направление v1: VALIDATION.md.
