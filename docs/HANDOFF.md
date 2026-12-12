# Передача проекта — Этапы I–V, 15 октября 2026

Рабочий проект C:/NoContent. Движок C:/Doriax/engine. Сборки C:/NoContent-build/gl, vk, core. Источник истины — текущий код; CURRENT_STATE.md описывает исторический аудит сентября, старые evidence-логи не доказывают состояние этой версии.

## Сначала прочитать

ARCHITECTURE.md → MOD_CONTRACT.md → KNOWN_ISSUES.md → VERIFICATION.md → BUILD.md. WHERE_TO_EDIT.md указывает нужный слой.

## Что изменено

PhysicsBackend отделяет World от движка. DoriaxPhysics создаёт одно тело на prefab в Scene комнаты и игрока. World::update считывает Jolt и не интегрирует гравитацию. PrefabRegistry считает реальные объёмы и массу; ModRegistry поддерживает type static/dynamic/kinematic и явные colliders. Динамика включает friction/restitution/sleep/velocity/impulse. WorldView отображает физическое вращение и повернутые offsets.

Перед каждым фиксированным шагом обязательно prepareFixedStep: он компенсирует чтение cached world pose в этой версии Doriax. Шаг 1/60 выполняет только Engine/Scene. Никаких исходников Doriax/Jolt в этой фазе не меняли; новые библиотеки не добавлялись.

Игрок имеет отдельно заданную массу 72/38 кг, физический probe опоры и плавную коррекцию скорости. Существующий Physics-мод: E — текстурированный шар, F — импульс. Legacy boxes/prefabs.json поддерживаются; halfHeight принимается с сообщением о миграции и не влияет на геометрию.

## Проверки

tools/dev.ps1 -Action test -Backend gl/vk запускает ctest, обычный smoke и --physics-smoke. Расширенный тест реально шагает PhysicsSystem с комнатой и игроком, затем запускает окно и отображает шар, повёрнутые compound/cylinder. См. evidence/stage-I-*-physics.log. Тестовые prefabs добавляются только при --physics-smoke.

Без окна: CMakeLists.txt + nc_tests. Без backend физические команды возвращают physics_unavailable; поддельной физики в тестах нет.

## Восстановление и Git

До правок сохранён полный ZIP:
C:/NoContent-backups/before-stage-I-20261014-180858.zip
SHA256: 7109E283697AC67208DE78ABE0EC98BB64F49E07CB8DC606D0EEA0A3F18F4F9F

Архив содержит NoContent/ и 109 записей, включая .gitignore и прежний World.cpp. Восстановление проверено распаковкой в отдельный каталог; исходный C:/NoContent не перезаписывался. Для возврата сначала сохранить текущие исходники, распаковать ZIP в отдельную папку и выбрать нужную версию; затем пересобрать с тем же Doriax/SDK. Не восстанавливать поверх работающего проекта автоматически.

Git доступен, но C:/NoContent пока без .git. .gitignore подготовлен; предложено создать репозиторий и начальный commit после согласования. ZIP не включает внешние Doriax, SDK и build-папки: они остаются существующими зависимостями.

## Граница следующей задачи

После Этапа I выполнен отдельный запрос метрик: WorldMetrics.h задаёт метры, чанки 16×16, комнату 16×16×5 и камеру 1.8 м; ChunkGrid.h/WorldView обеспечивают chunk-based render culling. Начальный радиус 4, допустим 0…32; текущая реализация сохраняет физику и ресурсы скрытых объектов. Сетка с origin -8 по X/Z оставляет комнату в чанке (0,0). Проверки и актуальные логи — в VERIFICATION.md.

Перед этим подэтапом сохранён C:/NoContent-backups/before-chunk-metrics-20261014-184207.zip. Это отдельная точка возврата к проверенной версии Этапа I.

После подэтапа исправлено ощущение медленного падения: playerFallGravityFactor=2.5 только при velocity.y<0, подъём по-прежнему с gravity factor 1 и jumpSpeed 6.2. Масса и размеры capsule не изменены. Перед исправлением сохранён C:/NoContent-backups/before-fall-fix-20261014-185237.zip. Актуальная проверка траектории в src/tests/PhysicsChecks.cpp и player-fall-fix logs.

Пользователь разрешил Этап II после графического подэтапа, затем отдельно Этап III 15 октября. Оба выполнены. Последующий запрос разрешил меню, выбор модов и сессии: см. дополнение ниже. Остальные крупные игровые системы отдельно не начинать.

По отдельному запросу выполнен графический подэтап: один холодный потолочный spot с тенями, более однородная правка первой бетонной текстуры всех поверхностей (concrete-uniform.png, по запросу пользователя), матовые материалы, реальные тени prefab. Архитектура и ограничения в ARCHITECTURE/KNOWN_ISSUES, промпт/asset в assets/textures/README.md. Кадр из игры — docs/evidence/room-graphics-preview.png; дополнительные QA-команды в BUILD.md. До правок сохранён C:/NoContent-backups/before-room-graphics-20261014-190511.zip. На момент графического подэтапа расширенные модовые этапы ещё не начинались.

ClientBridge::Runtime владеет отдельным Lua state. memoryBytes=8 MiB, totalMemoryBytes=128 MiB; 100000 инструкций/128 команд на callback, 50 мс мягкий deadline, ограниченный print. Protected trampoline охватывает bootstrap, entry, callback lookup/arguments и ответы API. ModRegistry::load(root) отказоустойчив; load(root,true) оставлен строгим валидатором для отрицательных тестов. World::disableMod блокирует prefab namespace и убирает owned/provider entities; App::syncView локализует ModResourceError. Ошибки native инвариантов остаются критическими. mod-diagnostics.jsonl обнуляется при старте игры, пишется вместе с [MOD_ERROR] в stdout.

Пользовательские __gc нельзя разрешать только под instruction hook: Lua GCTM отключает hooks. Проверяемый setmetatable запрещает __gc/__close. VM isolation не равна изоляции процесса; native allocations/decoder/OS OOM и жёсткое прерывание C-функций остаются ограничениями. Your UI пока каталог без widgets; ULTRAKILL dash остаётся not_implemented. Игрок ещё не полноценный character controller.

Этап II: tests/mod_tests.cpp — безоконные проверки изоляции, allocator failures, квот, callback boundaries, графа/ZIP/транзакций; tests/mod_failures.ps1 — девять запусков настоящей игры на каждом backend с faulty/required/independent модами и проверкой World/actual Jolt/Shape counts. startup_errors теперь требует живую игру при missing_manifest и критическое завершение при missing_shader. Полная текущая верификация — VERIFICATION.md.

До Этапа II сохранён C:/NoContent-backups/before-stage-II-20261014.zip, SHA256 273F9B223EB42ACA9718104D2F5E8B76AF41A814226B7606F2B8A8B536A82B8A. Архив содержит содержимое корня проекта (без внешней папки NoContent). Распаковка проверена в C:/NoContent-backups/restore-check-stage-II-20261014; .gitignore, исходный ClientBridge, uniform concrete и CMake доступны, hash ClientBridge совпал с сохранённым исходником. Для возврата сохранить текущий проект, распаковать отдельно и выбрать файлы; не перезаписывать рабочий проект автоматически. Doriax/SDK/builds в этот ZIP не входят. Git всё ещё не инициализирован.

## Текущая версия: Этап III

EventHub + ClientBridge реализуют register_action и events.on/off/declare/emit, lifecycle, player/entity/interact и contact begin/end. DoriaxPhysics агрегирует реальные worker-контакты в main-thread пары тел. Вызовы Lua из Jolt запрещены. Обязательно сохранять prepareFixedStep, единственный шаг Engine/Scene и shutdown Lua до разрушения view. Удаление тела должно завершать пары даже при отсутствии native removed callback.

Демомод mods/event_demo/client/main.lua: G создаёт шар/добавляет импульс; wall contact меняет цвет и публикует custom:wall_hit. E/F совместимы. Полный API, порядок FIFO/cursor, privacy/ownership, все квоты и unload — MOD_CONTRACT.md. Native timeout, normals/forces, manager UI/hot reload не реализованы.

tools/dev.ps1 -Action test -Backend gl/vk теперь запускает три ctest и обычный/Physics/Events smoke. nc_event_contract содержит 52 проверки, nc_mod_isolation — 102; реальные compound/wall/removal/ray проверки выполняются в --events-smoke, без поддельной физики. Все три конфигурации core/gl/vk Debug проверены; evidence/stage-III-* и VERIFICATION.md — актуальное подтверждение. Тестовые prefab добавляются для Physics/Events smoke.

До изменений: C:/NoContent-backups/before-stage-III-20261015.zip.
SHA256: F6543D4CCDAAAD53B10872359ADC81A7A59CF3CE7143CB6A9D4D261B5CD62F67.
В ZIP содержимое корня, без внешней папки NoContent. Отдельная распаковка проверена в C:/NoContent-backups/restore-check-stage-III-20261015 (.gitignore, ClientBridge, MOD_CONTRACT, concrete-uniform.png). Для возврата сначала сохранить текущую версию, распаковать отдельно и выбрать нужные файлы; Doriax/SDK/builds остаются внешними. Git пока не инициализирован.

## Меню и сессии, 15 октября

По новому запросу реализованы отдельные окна меню/создания/списка сессий/выбора источника модов/настроек. Подробности, формат миров модов и ограничения сохранения Lua — SESSIONS.md. Новый запрос разрешает GUI выбора модов и снимки сессий; прежние запреты этих задач в историческом плане больше не применяются к этому объёму. Следующие большие игровые этапы автоматически не начинать.

Главное меню теперь src/platform/Launcher.cpp (Windows, до создания renderer); хранение src/session/SessionStore.cpp; параметры комнаты/камеры WorldView; выборка модов ModRegistry::load(enabled). App сохраняет до ClientBridge::shutdown. Превью только собственного активного окна; Steam Workshop выключен. Esc — пауза, сохранение и в меню/выход. Lua восстанавливает ссылки через entity:spawn data.restored, VM globals не сериализуются. Сохранения %LOCALAPPDATA%/NoContent общие для GL/Vulkan, тесты только в отдельном NC_USERDATA.

Единственная внешняя правка: C:/Doriax/engine/platform/win/DoriaxWin.cpp читает NC_VSYNC при создании GL/Vulkan контекста, иначе сохраняет прежний compile-time default. Копия до изменения C:/NoContent-backups/DoriaxWin-before-session-menu.cpp. Копия проекта C:/NoContent-backups/before-session-menu-20261015.zip. Для восстановления нужно учитывать оба исходника; build-папки/SDK не входят в ZIP.

SHA256 before-session-menu-20261015.zip: A7F721EB808FAD3325566FD73A308127F645014F90077A8E91C39C5ABCFDEBF0. NC_PROJECT_ROOT теперь задаётся также target приложения, чтобы обе сборки открывали C:/NoContent/mods, а не разные runtime-копии.

Дополнение: главное меню теперь остаётся открытым при запуске игры. Launcher запускает выбранный backend отдельным процессом и хранит process handle до завершения; второй одновременный запуск блокируется. Возврат в меню активирует исходное окно по PID/классу окна, запасной новый запуск используется только при закрытом вручную launcher. Логи launcher отделены от игры; tools/dev.ps1 run проверяет launcher-errors.log. --launcher-smoke проверяет два реальных последовательных запуска с одним HWND, видимость/enabled окна во время игры, защиту повторного запуска и готовность к следующей сессии. Проверки: evidence/persistent-menu-{gl,vk}.log. Сохранения пользователя не менялись.

## Текущая версия: IV завершён, рабочая песочница V реализована

По запросу пользователя «доделай IV этап и приступай к V» добавлен полноценный менеджер модов: metadata, deps/conflicts, каскадное выключение с подтверждением, недоступные выбранные моды, источник Folder/ZIP/Modpack, фактический порядок выбранных модов, JSONL-ошибки и типизированные индивидуальные параметры. Глобальный профиль только для новых сессий; существующие хранят собственные modOptions. Никакого hot reload — следующий запуск. Native launcher сохраняется во время игры. Документация: MOD_MANAGER.md.

V содержит три независимых Lua-пакета playground/interaction/collision. Управление Z/X/C, K/H/J, B/V. Общее расширение публичного API: GameplayHost, player state/impulse, world ray/radius queries, settings и ограниченные UTF-8 notifications. Capabilities расширяют только оговорённые операции над чужими объектами; remove/position/color сохраняют ownership. HUD отдельной Scene: load UI-камеры до Text; нужны blit_glsl410.sdat и blit_spirv10.sdat. Правила модов в Lua, никакого специального C++-геймплея по их ID. SandboxChecks — только тесты. См. SANDBOX.md.

Пять ctest в core/GL/Vulkan, полный набор четырёх smoke на обоих рендерах, все семь сочетаний новых модов на настоящем Jolt, UI/session тесты, девять faulty cases и startup negatives прошли. Реальные backend UI-тесты запускать последовательно из-за foreground-превью. Свежие evidence и границы — VERIFICATION.md. Старые разделы выше описывают историю, включая уже заменённые ограничения IV/V.

До изменений сохранён C:/NoContent-backups/before-stages-IV-V-20261015.zip.
SHA256: 48CF01F8590825842582B4C4B76992DC2AA2CB8011D12FC8A290536E715532A2.
ZIP содержит содержимое корня без внешней папки NoContent. Отдельная распаковка в C:/NoContent-backups/restore-check-stages-IV-V-20261015 проверена, включая .gitignore и src/main.cpp. Не восстанавливать поверх работающего проекта: сначала сохранить текущее, распаковать отдельно, выбрать нужные файлы и пересобрать. Внешние Doriax/SDK/builds в архив не входят. Новых правок исходников Doriax в IV/V нет; прежняя NC_VSYNC-правка остаётся нужна. Git пока не инициализирован.

Для продолжения: полировка/контент, sound/VFX, нагрузочные и Release-проверки — отдельные задачи; не выдавать наличие демо за готовность этих систем. Старой сессии нужно явно включить новые моды через её шестерёнку/менеджер.

## Переносимый Release после IV/V

По запросу пользователя собран C:/NoContent-Portable/NoContent и NoContent.zip. 14 935 011 байт (14.24 МиБ), ZIP 8 377 739 (7.99 МиБ). Два renderer, общие assets/mods, статический C++ runtime, без SDK/source/build artifacts. Marker-based packageRoot в Launcher.h и соответствующие main/backend paths не меняют пути обычной dev-сборки. Нужны Windows x64 и GPU-драйвер (Vulkan loader из драйвера). Сохранения остаются общими в LOCALAPPDATA.

Оба Release собраны и все пять ctest прошли. Из перенесённой копии в пути с пробелом последовательно проверены launcher/Physics/Events/Sandbox GL+Vulkan, включая семь сочетаний модов. SHA256 каждого файла и всего содержимого ZIP проверены; исходная готовая папка без тестовых логов. Прежнее «Release не проверялся» относится к историческим этапам; другая машина и soak по-прежнему не проверены. Полные пути, размеры, evidence, hash ZIP и упаковка — PACKAGING.md; source tools/package.ps1 создаёт новую папку, portable-check.ps1 включён как tools/Check.ps1. Тестовая копия сохранена отдельно в NoContent-backups/portable-release-QA-20261015.

По запросу пользователя после просмотра скриншота удалены постоянный центральный прицел и строка подсказок модов. WorldView создаёт только временные уведомления; manifest.controls остаётся метаданными без автоматического вывода. Оба Release пересобраны, Sandbox семь сочетаний прошёл на GL/Vulkan; кадр без overlay — evidence/no-overlay-preview.png. Готовая папка обновлена без изменения модов/сохранений пользователя, ZIP пересоздан. Прежние exe/ZIP — NoContent-backups/before-overlay-removal-20261015. Новый чистый комплект 14 932 963 байт, ZIP 8 376 689; SHA256 ZIP 1C29EBE18B457B532BBF9A3978FEC4F510C78ADBC7E88D6505226F74B0393C4F.

## ULTRAKILL · Sandbox Arena — рабочий Lua-мод

Заменён старый placeholder mods/ultrakill. V включает/выключает режим, Shift dash (3 заряда), Ctrl slide, один дополнительный Space в воздухе, 1/2/3 revolver/shotgun/railcannon, LMB огонь, RMB удержать .45 с и отпустить alt, T удар/парирование, R перезапуск. Собственные модели, husk/drone AI, физические снаряды, HP/ближнее лечение, волны и D…ULTRAKILL style с decay/variety/air multipliers. Подсказка на русском снизу слева только при установленном и включённом моде: 5 с hold +1.2 fade. Intro можно отключить в параметрах. Прицела нет. UI здоровья/оружия/стиля только в режиме. Collision Reaction перенесён с V на N.

Вся логика режима — Lua. Общие API player_movement/ui_overlay, input state/bounds, raycast_direction и equip_model — GAMEPLAY_EXTENSIONS.md. Модель не имеет тела; namespace/parts ограничены. Host cleanup закрывает UI/модель/контроллер даже при ошибке мода. Найден и исправлен повторный cleanup после разрушения view: close не вызывает host при уже закрытой VM; App::~App делает shutdown до разрушения view, включая startup failures. prepareFixedStep и единый Engine step сохранены.

Оба Release: полный ctest + пять smoke; настоящий Jolt проверяет intro/fade, dash, double jump/отказ третьего, оружие/урон/стиль, волны, drone bolt/parry, повторный вход и unload. В Debug оба backend пересобраны и пять ctest прошли. Оба Release startup negatives прошли. Финальный комплект Check.ps1 -Full прошёл на обоих backend в отдельной QA-папке с изолированной userdata. Реальные кадры и evidence — VERIFICATION.md. После последних Lua-fixes portable full check пройден; все файлы готовой папки сверены с чистым манифестом, весь ZIP — по SHA256.

Готовые файлы обновлены: C:/NoContent-Portable/NoContent, NoContent.zip; отдельный ULTRAKILL-mod.zip (manifest в корне, для обновлённого engine). Существующие сохранения/наборы модов не редактировались; в старой сессии нужно включить мод. При загрузке режим выключен, restored arena entities Lua удаляет; боя в snapshot нет. README самого мода подробно описывает ограничения: пока нет звука/музыки/монет/полного арсенала/сложной навигации. Это собственная первая версия, не полная копия оригинала.

Копия прежней готовой папки/ZIP: C:/NoContent-backups/before-ultrakill-arena-20261015. QA и чистый snapshot комплекта: ultrakill-arena-QA-20261015 / ultrakill-arena-clean-20261015. Чистый размер 15 047 089 байт (14.35 МиБ), ZIP 8 414 582 байт. ZIP SHA256 C1D789C2A13B47CEFD687E337AF05783182FD7514DFE2E913CF957889D961797; mod ZIP SHA256 216B2CCE10AFD4EC13D1658DDD76C909633D5FF6E48C8B6721F00030851653F2.

## Актуально: ULTRAKILL 1.1 Movement & Weapons

По новым пользовательским референсам: собственные сетки оружия с сегментированными робот-руками, свет при выстреле, жёлтые частицы по бокам скольжения, компактный HUD. Полностью удалены AI/волны/HP и двойной прыжок. Вместо него — три Space-отскока от настоящих стен, только пока в воздухе, с обновлением после опоры. Стиль начисляется за движение и работу с обычными физическими предметами. V остаётся входом/выходом, подсказка 5+1.2 секунды сохранена, прицела нет.

Общие расширения: recipe.view_mesh (models JSON с ограниченными RGB-вершинами), ui.meter, ui.effect, player state feet/wall_normal. Исходники API — GameplayHost/ClientBridge/ModRegistry/WorldView; правила режима остаются Lua. Размер/цвет/треугольники валидируются, частицы <=96/owner и 256 total, flash <=4 владельцев и 75 мс; cleanup освобождает их вместе с моделью/UI/движением. Детали в GAMEPLAY_EXTENSIONS.md. Сетки воспроизводимы tools/build_ultrakill_models.py, готовые данные находятся в mods/ultrakill/models; Python в комплекте не нужен.

retired_settings позволяет старым сессиям игнорировать difficulty/enemies. Старые prefab husk/drone/bolt/spark сохранены только для совместимого чтения снимков, restored event удаляет их; исполняемых волн/врагов нет. Не удалять эти legacy-рецепты без миграции World::restore. Параметры менеджера теперь только speed/intro.

Оба Release пересобраны, пять ctest/пять smoke прошли; новый Native тест проверяет именно отсутствие AI/двойного прыжка и три wall hops, свет, искры, UI, миграцию и очистку. Vulkan дополнительно отрисовал все три сетки и эффекты, GL кадры просмотрены. Evidence и ограничения — VERIFICATION.md. Исторические разделы 1.0 выше больше не описывают текущее поведение.

Готовый комплект 1.1 установлен в C:/NoContent-Portable/NoContent, архивы NoContent.zip и ULTRAKILL-mod.zip обновлены. Старый комплект — before-ultrakill-v11-20261015. Чистый размер 16 088 419 байт (15.34 МиБ), ZIP 8 510 881, mod ZIP 78 808. SHA256 полного ZIP: CD4BC38F30D08EF466BE0CC90A777AE6A13D401BE7ECEB4F846D8060EE5A08B8; mod ZIP: F5BCD56ACBBC439FD47357D76DEBCB22E5E3FCF68839C13970CB9067B470F689. Проверены все файлы готового комплекта по манифесту и каждый файл ZIP. QA Check.ps1 -Full прошёл на обоих рендерах, отдельная userdata; QA/clean вынесены в ultrakill-v11-QA-20261015 и ultrakill-v11-clean-20261015. Debug обоих backend пересобран, пять ctest прошли; startup negatives обоих Release прошли. Личные моды/логи/сохранения не удалялись.

## 2026-10-15 — ULTRAKILL 1.2: supplied V1 arms, one-handed viewmodel, instrument HUD
Imported the actual forearm/palm/finger triangles from the user-provided Downloads/v1-ultrakill.zip glTF; source retained under art/v1-reference, untouched original archive. Runtime JSON meshes bake subdivided source texture samples into linear vertex colors. Full body and Python tooling are excluded from portable distribution. Right hand holds every gun; left hand appears briefly on T and retracts after 0.2s. Both clear on V/unload. Weapons now include additional chamber flutes, screws, rails, charge screens, barrel hardware and coil wiring. Walking viewmodel motion is independently vertical-dominant with speed gating.
HUD: shared bounded optional ui.meter style (sidearm/scatter/coil/segments/rank), code-authored cyan silhouettes on translucent bevelled plates, three stamina cells, weapon readiness; score panel appears when scoring. No invented health system. Texture paths must use asset://ui/, not assets/ui/ (checked in real rendered captures). No gameplay branch by mod id in renderer. Existing seven-argument API stays compatible; style validation covered by platform tests. Native test additionally verifies punch retraction, vertical motion, segment count and cleanup.
Release GL/VK five ctest + five gameplay smoke tests passed (ultrakill-v12-{gl,vk}-regression.log). Portable Full passed both renderers including launcher persistent-menu checks; final ZIP variant also passed actual ULTRAKILL smoke on both renderers after final finger pose adjustment. GL screenshots reviewed for all weapons, punch, fire, slide: docs/evidence/ultrakill-v12-*.png. No enemies/waves/doublejump; max3 wall jumps, sparks, muzzle lighting and N charge detonation retained.
Ready C:/NoContent-Portable/NoContent updated preserving unrelated mods/logs/saves. All manifest files match clean source and every ZIP entry checked byte-for-byte. Clean package 20,382,872 bytes (19.44 MiB); NoContent.zip 8,977,648 bytes, SHA256 CEAA3876067BFEB323FA98A0E416FE0E616967839EF7E52AD98B70385B1E6F1F. ULTRAKILL-mod.zip 507,030 bytes, SHA256 0FB3948DAC43BEB62399B565884E68DCB9585CC5916633101C5CF98640690556. Backups: before-ultrakill-v12-20261015; QA and clean: ultrakill-v12-{QA,clean}-20261015. The separate ZIP needs the updated engine/HUD assets; bundled copy is already installed.
Debug GL/VK also rebuilt and passed all five contract tests plus native ULTRAKILL smoke; evidence ultrakill-v12-{gl,vk}-debug-check.log.
