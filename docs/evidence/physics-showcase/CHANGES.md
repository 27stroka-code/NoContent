# Изменения Physics Showcase 0.5.0

## Мод

`mods/physics_exam/client/main.lua` — три оформленные сцены, готовность и запуск по N, ручная нагрузка B, восемь вариантов удара, R-тур, камеры C, HUD H, сохранение и повторное получение серверных handles. Вся логика опыта остаётся в моде.

`mods/physics_exam/server/prefabs.json` — настоящие коллайдеры подготовленного разбиения и рецепты фрагментов, бассейн, пять тел разных материалов, составные секции моста и крепёж. `manifest.json` — версия 0.5.0 и отдельные настройки декоративного качества/серверного бюджета/нагрузки.

`mods/physics_exam/models/` — 192 GLB для двух толщин стены × 24 полигона × четыре состояния, плюс модель поверхности воды. Геометрия воспроизводима генератором; исходная текстура дерева сохранена.

`mods/physics_exam/sounds/` — три собственных WAV для бетона, металла и воды. `ui/hud.json` — компактные метрики сверху слева.

## Универсальные расширения NoContent

- `src/server/PrefabRegistry.h/.cpp`, `src/mods/ModRegistry.cpp` — выпуклая призма, объём/валидация polygon, metadata подготовленного разрушения, раздельные лимиты ресурсов/тел.
- `src/physics/PreparedFracture.h` — проверка геометрии, покрытия, принадлежности и графа.
- `src/physics/Server.h/.cpp`, `Models.cpp`, `Types.h` — prepared fracture, энергетически ограниченные импульсы, неподдерживаемые части, кратковременное раскрытие трещины, восстановление контактов, срок жизни осколков и owner-scoped перечисление назначений/соединений.
- `src/physics/JoltAccess.h/.cpp`, `HeadlessJolt.cpp`, `src/doriax/DoriaxPhysics.cpp` — одинаковые реальные convex hull в обоих мирах, collision groups для раскрытия, корректное создание тонких коробок через существующий Doriax convex hull.
- `src/session/PhysicsJson.cpp` — optional contact_releases с проверкой границ и удалением опустевших групп при сохранении.
- `src/materials/MaterialRegistry.cpp` — номинальные механические свойства базового бетона/стали, активируемые назначенной физической моделью.
- `src/client/GameplayHost.h`, `ClientBridge.h/.cpp`, `PlayerPresentation.h` — nc.ui.particles, перечисления физических назначений/соединений, необязательные точки камеры, меньшая память API closures, ограниченная отложенная доставка пачек серверных событий.
- `src/doriax/ParticleEffects.cpp`, `WorldView.h/.cpp`, `Presentation.cpp`, `PlayerPresentation.cpp` — пул и batching пыли/крошки/брызг/колец/пузырей, произвольный обзорный ракурс через общий API.

Doriax engine и файлы ULTRAKILL/Minecraft не изменялись.

## Проверки и документация

`ProjectBuild.cmake`, `cmake/CoreTargets.cmake`, `tests/physics_lib_tests.cpp`, `event_tests.cpp`, `camera_animation_tests.cpp` — новый geometry/physics тест и регрессии API, квот и burst delivery.

`src/tests/NativeSessionMetrics.h`, `src/main.cpp` — opt-in изолированные QA-маркеры сохранения/снимка и метрики кадров. Обычная игра их не активирует. Захват не использует рабочий стол и не переводит пользовательские окна в фокус.

`tools/generate_physics_showcase.py`, `test_physics_showcase_native.py`, `physics-exam-session.json`, `docs/PHYSICS_EXAM.md`, `docs/PHYSICS_LIB.md`, `docs/evidence/physics-showcase/` — генератор, реальные native прогоны, инструкция, описание API и доказательства.

Полный список файлов установленного пакета и SHA-256: `installed-manifest.json`. Резервная копия и целевой каталог: `installation.json`. Существующие пользовательские сохранения и настройки не заменяются.
