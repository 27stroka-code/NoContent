# Где менять проект — Этапы I–III

Править исходники в C:/NoContent, а не runtime-копии C:/NoContent-build.

| Задача | Файлы |
| --- | --- |
| Prefab, физический тип, плотность, коллайдеры | mods/<id>/server/prefabs.json; описание в MOD_CONTRACT.md |
| Структура/валидация физики и объёма | src/server/PrefabRegistry.h, PrefabRegistry.cpp |
| Проверка команд, владельцы, авторитетные копии состояния | src/server/World.h, World.cpp |
| Независимый от движка физический контракт | src/server/PhysicsBackend.h |
| Подключение к Jolt, плотность, тела, queries, преобразования | src/doriax/DoriaxPhysics.h, DoriaxPhysics.cpp |
| Комната, capsule, масса при приседе, ходьба, камера | src/doriax/WorldView.cpp |
| Метры, размер чанка/комнаты, высота камеры, начальная дальность | src/server/WorldMetrics.h |
| Чанковые координаты, радиус и пересечение границ | src/server/ChunkGrid.h |
| Отсечение объектов по чанкам | WorldView::visualChunks/updateChunkVisibility; setRenderDistanceChunks |
| Светильник, конус, яркость, оттенок, параметры теней | WorldView::createCeilingLight |
| Бетонный материал и масштаб плитки | WorldView::createRoom, tileBoxInMetres; assets/textures/concrete-uniform.png |
| Сохранение реального кадра для визуальной QA (GL) | src/tests/GraphicsCapture.cpp; --graphics-capture |
| Отображение позиции/вращения и текстур prefab | WorldView::sync |
| Lua-команды и сериализация metadata | src/client/ClientBridge.cpp |
| Lua-изоляция, allocator, квоты, отключение зависимых модов | ClientBridge.h/.cpp; LuaLimits, Runtime, invoke, disableMod |
| Именованные actions, subscriptions, custom events, FIFO | src/client/EventHub.h/.cpp; ClientBridge::eventApi/pumpEvents |
| Начало/конец контактов и агрегирование compound | DoriaxPhysics::recordContact/flushContacts/unbind; PhysicsBackend::takeContacts |
| События появления/удаления | World::observe; observer в ClientBridge |
| События игрока и реальный ray-interact | WorldView::setPlayerEventSink/interactionTarget; main.cpp keyDown/keyUp |
| G-демо событий | mods/event_demo/client/main.lua, server/prefabs.json |
| Тесты API событий и реальной физики | tests/event_tests.cpp; PhysicsChecks::verifyContactEvents; smoke.ps1 -Events |
| Блокировка prefab и очистка owned entities/тел | World::disableMod, isPrefabAvailable |
| Структурированная диагностика и ошибки текстур | src/mods/ModDiagnostic.h; App::syncView; mod-diagnostics.jsonl |
| Загрузка папок/ZIP и зависимостей | src/mods/ModRegistry.cpp, ModFileSystem.cpp |
| Меню, startup/shutdown, фиксированный шаг | src/main.cpp |
| Тесты геометрии/массы/JSON/Lua/ZIP без окна | tests/core_tests.cpp |
| Проверки изоляции/квот/графа/очистки без окна | tests/mod_tests.cpp |
| Сбои модов в настоящей игре GL/Vulkan | tests/mod_failures.ps1 |
| Реальные Jolt-проверки и тестовые формы для GPU | src/tests/PhysicsChecks.cpp; только --physics-smoke |
| Запуск, контроль marker, отрицательные startup-тесты | tools/dev.ps1, tests/smoke.ps1, tests/startup_errors.ps1 |
| Добавление C++ файлов в игровую сборку | ProjectBuild.cmake |
| Headless-библиотеки | cmake/CoreTargets.cmake |

Новый мод: manifest.json + client/main.lua + server/prefabs.json при непустом content. Текстуры — внутри textures/. Legacy prefabs.json и boxes поддерживаются. После правок выполнить build и перезапустить игру.

Не добавлять новую гравитацию в World::update и не запускать Jolt Update из onUpdate: шаг уже делает Engine через Scene. Для физических корней сохранять prepareFixedStep перед каждым шагом.

Этапы IV–V: схема manifest/параметры — src/mods/ModRegistry.* и ModOptions.h; профили/сессии — src/session/SessionStore.*; менеджер — src/platform/Launcher.cpp. Публичные игровые callbacks — src/client/GameplayHost.h, Lua-маршрутизация/права — ClientBridge.cpp, реальный луч/импульс/HUD — WorldView.*. Поведение новых модов — mods/playground, mods/interaction, mods/collision; сочетания на настоящем Jolt — src/tests/SandboxChecks.cpp. Форматы и границы — MOD_MANAGER.md, SANDBOX.md.
