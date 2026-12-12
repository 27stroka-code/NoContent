# Проверка — Этапы I–III и графика, 15 октября 2026

## Меню и сессии: последующий запрос 15 октября

Обе графические сборки Debug собраны. В core/gl/vk прошли четыре ctest: прежние 72 core + Lua assertions, 102 isolation, 52 event и новые 25 session/settings/save проверок. Полная регрессия обычного/Physics/Events smoke прошла GL и Vulkan: evidence/menu-{gl,vk}-regression.log, menu-core-contracts.log. Полный набор девяти fault-запусков и negative startup в этом запросе повторно не запускался; предыдущие результаты Этапа III сохранены.

tests/sessions.ps1 прошёл последовательно в GL и Vulkan: реальные окна точных клиентских размеров, создание комнаты 20×24×6, редактирование модов/частоты, применение языка/громкости/чувствительности в controls, все три действия паузы и возвращение enabled-состояния владельцу. Оконный тест и сохранение/загрузка — evidence/menu-{gl,vk}-{windows,create,resume,open-room,mod-world}.log. Снимки интерфейса визуально проверены и скопированы в evidence/menu/*.png; в русской версии расширена кнопка создания и сокращён вывод чисел размеров, чтобы не обрезать текст.

Игровой тест проверяет реальные позиции Jolt стен/потолка, отсутствие тела потолка в открытой комнате, передачу чувствительности, восстановление тела и ID, фильтрацию выключенных модов. Снимок сохраняется через настоящий таймер автосохранения со сдвигом исходного момента только в smoke-режиме. Создаётся PNG собственного игрового окна; первый preview не заменяется при повторной загрузке. Проверен мир Collision lab из server/worlds.json с двумя реальными объектами и одним включённым модом. Графические тесты превью активируют собственное тестовое окно; пользовательская userdata не меняется.

Переключение backend проверено реальными перезапусками GL → Vulkan и Vulkan → GL с тем же ID и восстановленным объектом: evidence/menu-gl-to-vk-handoff.log и menu-vk-to-gl-handoff.log. Источник mods теперь общий C:/NoContent/mods (макрос NC_PROJECT_ROOT явно задан target приложения), исходники и runtime-копии не смешиваются. VSync задан до создания контекста; точное расписание презентации драйвера не измерялось. Изменение физического режима монитора в fullscreen, звук на слух, длительные 5/10/30 минут реального ожидания, разные DPI/мониторы/ПК и Release отдельно не проверялись. Само сериализованное значение громкости и вызов AudioSystem присутствуют; контент пока не предоставляет звукового теста.

Сохраняются C++ мир/игрок, а не произвольный Lua heap. Восстановленные объекты сообщаются модам через entity:spawn restored=true. Превью требует видимого собственного активного окна; подробности — SESSIONS.md. Перед изменениями сохранены ZIP и внешний DoriaxWin.cpp, SHA256 и пути в HANDOFF.md. Единственное изменение движка — чтение NC_VSYNC для Windows GL/Vulkan, остальные механизмы реализованы в проекте.

## Этап III: текущая версия

Core, OpenGL и Vulkan Debug успешно собраны. В каждой конфигурации прошли все три ctest: 72 проверки core плюс Lua assertions, 102 проверки изоляции/ошибок и 52 проверки нового событийного API. Логи — evidence/stage-III-{core,gl,vk}-contracts.log. Проверяются регистрация/press/release/repeat, права и копии payload, lifecycle/unload, подписки и их отмена, stale ID, публичные события зависимостей, рекурсия, предел очереди и ресурсов, бесконечный обработчик и allocator failure при создании event-таблицы. RoutingBackend проверяет только политику маршрутизации, не заменяет настоящие физические проверки.

В GL и Vulkan прошли обычный, Physics и Events smoke: evidence/stage-III-{gl,vk}-regression.log. Events smoke реально шагает Scene/Jolt: compound даёт ровно один begin/end с полом, шар ударяется в стену и отскакивает, удаление тела завершает контакт у оставшегося объекта. Камерный луч выбирает объект на 2 м и не выбирает на 4 м. Затем обычные key handlers G вызывают Lua spawn/impulse, wall begin меняет цвет, wall end доставляется; отключение вызывает unload и убирает subscriptions/actions/World/Jolt/Shape. Подробные runtime-логи — evidence/stage-III-{gl,vk}-events.log. Клавиатура вызвана через зарегистрированные обработчики тестом; отдельной ручной проверки физического нажатия клавиш не было.

Девять сценариев tests/mod_failures.ps1 повторно прошли на каждом backend: syntax/start/runtime/action/instruction/memory/world_bounds/finalizer/texture, независимый мод продолжает работу, обязательный потребитель и ресурсы удаляются. Скрипт сохраняет свежую регрессию в evidence/stage-II-* (исторический префикс сохранён). Startup negative checks также повторены: missing_shader критичен, missing_manifest отключает chair с успешным завершением игры. Логи — evidence/stage-III-{gl,vk}-startup.log и -missing-{shader,manifest}.log. Runtime-файлы восстановлены в finally.

Backup до этапа и отдельная распаковка проверены, SHA256 — HANDOFF.md. Графические материалы и физические массы/контроллер не менялись. Не запускались Release, другой GPU/ПК, длительная нагрузка, общий процессный OOM, fuzzing и GPU validation layers. Нового pixel comparison нет. Контакты без нормалей/сил, очередь ограничена и может пропускать системные события при перегрузке; soft deadline не прерывает native C-вызов. Это историческая проверка Этапа III; актуальные результаты IV–V приведены ниже.

Windows x64, Visual Studio 2022, Debug, локальный Doriax/Jolt, Lua 5.4.7; OpenGL и Vulkan. Проверки до изменений: ctest и запущенные игровые smoke прошли на обоих backend.

## Этап II: историческая проверка 14 октября

Сборки GL/Vulkan/core Debug прошли. ctest содержит nc_core_contract и nc_mod_isolation с timeout 20 с; nc_mod_isolation завершил 102 проверки на каждой сборке. Новый безоконный набор проверяет globals/библиотеки/string metatable/nc между state, syntax/entry/start/action/update ошибки, запрет финализаторов и опасных библиотек, instruction/command/log/time/script-size лимиты, memory allocation failures в state/bootstrap/строке/таблице/ответе nc, aggregate allocator, транзитивное/idempotent отключение, очистку World, блокировку prefab, ошибки JSON/ZIP/модпака/дубликатов/циклов, отсутствие частичной публикации prefab и сохранение критических backend exceptions. Проверены UTF-8/управляющие/бинарные строки диагностики. Логи — evidence/stage-II-{core,gl,vk}-contracts.log.

Девять сценариев tests/mod_failures.ps1 реально запускали NoContent с независимым и зависимым тестовыми модами на КАЖДОМ backend: syntax, on_start, on_update, on_action, instruction quota, Lua memory quota, физический выход за границу мира, запрещённый __gc и неисправная текстура. В каждом пройдены gameplay/shader/texture/shutdown smoke; независимые update/action продолжаются, проблемный мод и обязательный потребитель отключаются, JSONL содержит ID/этап/тип/причину, у syntax есть строка. Owned entities удалены; ранее отображавшиеся Shape удалены; финальные World/backend/Shape counts = 1/1/1, фактический Jolt GetNumBodies равен комнате + игроку + живым World entities. Логи/JSONL — evidence/stage-II-{gl,vk}-{syntax,start,runtime,action,instructions,memory,world_bounds,finalizer,texture}.*. Тестовые папки ii_* убраны из обеих runtime/mods.

Регрессия обычного и расширенного физического smoke прошла GL/Vulkan: реальные контакты, формы, масса/плотность, шаг, сон, телепорт, прыжок/присед/падение, chunk culling, вращение, GPU материалы и холодный свет. Логи — evidence/stage-II-{gl,vk}-physics.log и -smoke.log. Отрицательный startup: missing_shader остаётся критическим без smoke.ok; missing_manifest отключает chair, оставляет независимый physics и игру живыми со smoke.ok. Файлы восстановлены; логи — evidence/stage-II-{gl,vk}-missing-{shader,manifest}.log.

Backup restore отдельно проверен: before-stage-II-20261014.zip, SHA256/каталог в HANDOFF.md. Исходники Doriax/Jolt не изменены; сторонние библиотеки не добавлялись. На момент этой исторической проверки механизмы Этапов III–V ещё не были реализованы.

Не запускались Release, другой ПК/GPU, долгий soak, общий процессный OOM и fuzzing. Lua allocator failures проверены, но это не проверка общей памяти процесса. Мягкий deadline не прерывает зависший native вызов; Lua VM не является изоляцией ОС. Визуальный screenshot остался от последней правки uniform concrete; на Этапе II графика проверялась оконным запуском/состоянием GPU без нового pixel comparison.

## Подэтап: метры и чанки

Повторно пройдены configure/build, ctest, обычный и расширенный оконный smoke OpenGL/Vulkan Debug; отдельный core Debug build/ctest.

- Физический пол 16×16 м, столкновение с потолком y=5 м.
- Базовая высота камеры 1.8 м от ног на поверхности; масса 72/38 кг сохраняется после изменения collider.
- Корректные чанковые границы, отрицательные координаты, радиус 0/4, проверка некорректных значений.
- Скрытие настоящих Shape за пределами окна, возврат при переходе камеры в чанк, показ повёрнутого составного объекта на границе.
- Сохранение World entity и Jolt-тела при отсечении; возврат исходной сцены после теста.
- Прыжок/приземление при высоком потолке проверяются по игровому времени, а не фиксированному номеру кадра. Предельное время ожидания приземления 3 секунды.

Логи текущего подэтапа: evidence/chunk-metrics-gl.log, chunk-metrics-vk.log, chunk-metrics-core.log. Ни UI дальности, ни chunk streaming, ни voxel terrain не заявляются реализованными. Проверки startup ниже относятся к предыдущему Этапу I; в этом подэтапе они повторно не запускались.

Короткий Debug-прогон новой комнаты: 676 физических шагов, GL в среднем 0.199 мс (максимум 1.551), Vulkan 0.231 мс (максимум 3.123). Условия и ограничения измерения те же, что описаны ниже; это не benchmark нагрузки на множество чанков.

## Итоговые проверки

После запроса сделать бетон монотоннее активна concrete-uniform.png: более однородная правка первой текстуры встроенным image_gen. Повторно пройдены GL/Vulkan Debug build и обычный игровой smoke с проверкой загрузки текстур, света и теней. SHA256 исходного asset совпадает с обеими runtime-копиями. OpenGL-кадр evidence/room-graphics-preview.png обновлён и осмотрен. Полный расширенный физический тест для этой замены текстуры повторно не запускался.

После выбора пользователем первого варианта бетона (concrete-original.png) повторно пройдены GL/Vulkan Debug build и обычный игровой smoke, включая загрузку текстур и проверку света/теней. SHA256 исходного asset и обеих runtime-копий совпадает. Обновлён и осмотрен OpenGL-кадр evidence/room-graphics-preview.png. Полный расширенный физический тест для этой замены текстуры повторно не запускался.

Графический подэтап: GL/Vulkan Debug build/ctest, обычный и расширенный smoke прошли. Проверены ровно один холодный spot, активная shadow atlas, загрузка текстур всех шести поверхностей, матовые PBR материалы и lit/shadowed/casting prefab. Верхняя полоса стен находится вне прямого конуса. Проверки missing shader/manifest тоже пройдены на обоих backend, после восстановления runtime файлов обычный smoke снова успешен. Прямым чтением OpenGL framebuffer сохранён и осмотрен docs/evidence/room-graphics-preview.png; после устранения self-shadow aliasing на стенах полосы отсутствуют. Vulkan проверен запуском/состоянием GPU, без визуального readback. Логи: evidence/room-graphics-gl.log, room-graphics-vk.log. Пиксельного сравнения или GPU performance benchmark нет.

Дополнительное исправление падения игрока проверено реальным контроллером и Jolt на GL/Vulkan Debug: подъём около 0.63 с, спуск около 0.40 с; тест сохраняет высоту прыжка 1.7…2.05 м и проверяет неизменность массы/размеров стоя и при приседе. Перестроение capsule в воздухе сохраняет усиленную гравитацию. Configure/build, ctest и оба оконных smoke прошли. Логи: evidence/player-fall-fix-gl.log, player-fall-fix-vk.log.

| Проверка | Результат |
| --- | --- |
| GL Debug configure/build, ctest, обычный игровой smoke | PASS |
| Vulkan Debug configure/build, ctest, обычный игровой smoke | PASS |
| Независимый core Debug build/ctest | PASS |
| --physics-smoke GL и Vulkan с реальным Jolt | PASS |
| Импульс: массы 1 и 2 кг получают скорости 1 и 0.5 м/с | PASS |
| 30 шагов 1/60 без промежуточного рендера: нет отката позы/двойной гравитации | PASS |
| Свободное падение за 20 шагов: совпадает с одним источником гравитации | PASS |
| Отражение шара от стены; передача импульса двум телам | PASS |
| Контакт с реальной capsule игрока при работающем контроллере | PASS |
| Static prefab отражает dynamic; kinematic двигается и толкает dynamic | PASS |
| Cylinder и compound: масса из объёма, столкновения со стенами | PASS |
| Пол, различие трения, сон, явное пробуждение, импульс после сна | PASS |
| Телепорт переживает следующий шаг, удаление освобождает тела | PASS |
| Игрок прыгает с физического prefab | PASS |
| Повёрнутые compound/cylinder: pose/offsets совпадают с backend, GPU готов | PASS |
| Шар существующего Lua Physics-мода: создание, текстура, динамика | PASS |
| Присед уменьшает collider и отдельно заданную массу; прыжок/приземление/Q/shutdown | PASS |
| Отсутствующий shader/manifest: диагностика, завершение, нет ложного smoke.ok | PASS GL/Vulkan |

Игра действительно запускалась. Расширенный тест включает 646 шагов PhysicsSystem в текущей Scene и последующий оконный игровой smoke. Это не pixel comparison и не ручная оценка ощущения управления.

Логи: evidence/stage-I-gl-physics.log, stage-I-vk-physics.log, stage-I-core-tests.log; startup diagnostics сохранены в runtime missing_shader.log/missing_manifest.log. Старые evidence-файлы относятся к предыдущим версиям.

## Headless-контракты

Проверяются ID, лимиты, владельцы, NaN/Infinity и аргументы Lua; папки/ZIP/модпаки/зависимости; масса box/sphere/cylinder; явная mass и density; отдельная collision geometry вместо visual AABB; недопустимые размеры/плотность/трение/нулевая масса/collider count. Нет backend — physics_unavailable, никакого floor bounce fallback.

## Короткое измерение Этапа I до увеличения комнаты

В данном Debug-прогоне 646 шагов PhysicsSystem:
GL — среднее 0.166 мс, максимум 0.837 мс;
Vulkan — среднее 0.215 мс, максимум 1.216 мс.

Это небольшая сцена, тесты двух backend выполнялись параллельно. Числа не доказывают преимущество рендера и пригодность для слабых ПК. Измеряется сам вызов PhysicsSystem::fixedUpdate, без prepareFixedStep, Lua, World readback, GPU и полного кадра. Численных измерений до изменения не было; сравнение производительности со старой симуляцией не заявляем.

## Не проверено

Release, другая машина/GPU, долгий stress/soak, 64 тела, GPU validation, ZIP fuzzing, память/OOM, жёсткие пределы времени Lua, безопасность публичных модов. Нет гарантии битового детерминизма Jolt между машинами. Нет автоматической pixel QA.

Исходники Doriax не редактировались. ZIP до правок и порядок восстановления указаны в HANDOFF.md. Команды — в BUILD.md.

Уточнение поведения меню: по следующему запросу окно launcher сохраняется при игре и после выхода. В GL/Vulkan --launcher-smoke дополнен двумя настоящими запусками дочерней игры с проверкой неизменного HWND меню, видимости/enabled во время игры, блокировки параллельного старта и возможности повторного запуска. Возврат использует существующее окно по PID. Полная проверка сессий повторена на обоих backend; evidence/persistent-menu-{gl,vk}.log. Логи launcher и игры разделены.

## Актуальная проверка IV–V, 15 октября 2026

- Все пять ctest прошли в core, GL и Vulkan Debug: nc_core_contract, nc_mod_isolation, nc_event_contract, nc_session_contract, nc_mod_platform. Проверены schema/defaults/false/диапазоны/choice, зависимости/конфликты/каскад, профили и параметры сессий, повреждённая строка диагностики, отсутствие capabilities и запрет удаления/телепорта/цвета чужого объекта, границы новых API. Evidence: stage-IV-V-{core,gl,vk}-contracts.log.
- Полный dev.ps1 test завершился успешно на GL/Vulkan: пять ctest, обычный, Physics, Events и Sandbox smoke. Evidence: stage-IV-V-{gl,vk}-regression.log. Все семь непустых сочетаний трёх Lua-модов прошли на настоящем Jolt: создание трёх форм/масс, захват лучом, бросок, контактное взведение, импульс чужому предмету и игроку, более сильный подброс в приседе, сохранение чужого предмета при unload инструмента, очистка тел/визуальных ресурсов/действий/подписок. Детали: stage-V-{gl,vk}-sandbox.log; SANDBOX.md.
- tests/sessions.ps1 повторён последовательно на обоих backend после последних UI-правок: новые/старые/открытые/модовые миры, persistent menu, менеджер, схемы, JSONL-причина ошибки, общий профиль 333/false и отдельное значение сессии 222, повторные запуски и снимки. Evidence: stage-IV-{gl,vk}-manager-sessions.log; stage-IV/mod-manager.png, mod-options.png, mod-errors.png. Использованы отдельные NC_USERDATA, сохранения пользователя не менялись.
- Девять реальных ошибочных модов на каждом backend повторно прошли tests/mod_failures.ps1: syntax/start/runtime/action/instructions/memory/world_bounds/finalizer/texture. Игра жива, независимый мод работает, required-потребитель отключён, тела/Shape очищены. Evidence: stage-IV-V-{gl,vk}-failures.log и обновлённые stage-II-*.
- tests/startup_errors.ps1 на GL/Vulkan: missing_shader критичен, missing_manifest локализован. Runtime-файлы восстановлены; после отрицательных проверок обычный smoke успешно повторён на обоих backend. Evidence: stage-IV-V-{gl,vk}-startup.log.

UI/HUD требуют blit shader и отдельную загруженную UI-камеру: оба backend проверены после исправления этих двух обнаруженных проблем. Подсказки берутся из manifest, игрового кода для конкретных новых модов в C++ нет. Проверки относятся к Debug на текущей машине; Release, другая GPU/ПК, длительный soak и полная сериализация Lua не заявляются. Звуки/VFX/урон/разрушения в демомоде взрыва не реализованы.

## Release / переносимый комплект

После IV/V по отдельному запросу проверены оба Release: пять ctest в каждом и launcher/Physics/Events/Sandbox из перенесённой папки с пробелом в пути и внешним рабочим каталогом. Каждый packaged/ZIP файл сверен по SHA256. Подробности и evidence — PACKAGING.md. Ограничение «Release не проверялся» выше историческое; другая машина/GPU и soak всё ещё не проверялись.

## ULTRAKILL Sandbox Arena, 15 октября 2026

Оба Release: пять ctest и все пять smoke прошли, включая семь исходных Sandbox-комбинаций и новый --ultrakill-smoke. Native проверка: подсказка видна до пяти секунд/остаётся во время fade/убирается после; V включает режим; реальный рывок, один дополнительный прыжок и отказ третьего; модели трёх видов оружия, луч в реального противника, урон/удаление/начисление стиля; следующая волна, физический снаряд дрона, парирование; повторный вход/выход и отключение с очисткой World, UI, модели и контроллера. Проверки проходят в Scene/Jolt, без поддельной физики. Evidence: ultrakill-{gl,vk}-regression.log и ultrakill-{gl,vk}-native.log.

Headless nc_mod_platform дополнен отказами без capabilities, диапазонами motion/velocity, UTF-8/anchor/lifetime label, чужим namespace модели и host cleanup. Оба Release startup negatives (missing_shader критичен, missing_manifest локален) повторены после App lifetime fix: ultrakill-{gl,vk}-startup.log. Реальные кадры: ultrakill-entry-hint.png, ultrakill-mode-preview.png; русский текст проверен визуально. Переносимый Check.ps1 -Full включает новый smoke; отдельная тестовая userdata сохраняет личные сессии.

Не заявляются полная копия ULTRAKILL, звук/музыка, все виды оружия, точный баланс/анимации оригинала, сложная навигация, сериализация боя и другой ПК/GPU. Режим после загрузки выключен, свои старые боевые тела Lua удаляет через restored event.

## ULTRAKILL 1.1 — актуальные изменения по новым референсам

Противники/волны/двойной прыжок удалены из исполняемой Lua-логики. Исторические проверки 1.0 выше описывают прежнюю версию. Текущий --ultrakill-smoke проверяет десять секунд без автоматического спавна; отсутствие воздушного прыжка без стены; три настоящих отскока с четвёртым отказом и восстановлением после приземления; скольжение/жёлтые частицы/их удаление; собственные детальные сетки и панели; настоящий point light при выстреле и его завершение; импульс обычному чужому предмету, сохранность этого предмета после выхода; удаление восстановленного тела старой арены и игнорирование двух прежних настроек. Всё в настоящем Scene/Jolt.

Оба Release: пять ctest и пять smoke прошли, включая прежние семь Sandbox-комбинаций. Evidence ultrakill-v11-{gl,vk}-regression.log. nc_mod_platform дополнен проверкой границ цвета/value/типа эффектов, отказом без ui_overlay и корректной передачей запроса хосту. Vulkan дополнительно запускался с реально отрисованными каждой из трёх моделей и настоящей стрельбой/скольжением: ultrakill-v11-vk-rendered.log.

OpenGL framebuffer просмотрен вручную: ultrakill-v11-{1,2,3}-normal.png, ultrakill-v11-1-fire.png (видно освещение бетона), ultrakill-v11-1-slide.png (видны жёлтые искры с обеих сторон). Во время проверки исправлена невидимость ранних искр вне нижнего края FOV; эмиссия согласована с видом от первого лица. Последний кадр скольжения снят после перехода камеры в присед. QA-флаги: --graphics-capture --preview-key V, опционально --preview-weapon 2/3, --preview-fire/--preview-slide; для Vulkan те же флаги с --smoke проверяют отрисовку без framebuffer capture.

Сетки авторские, без импорта чужих файлов: 2064/2224/2760 треугольников вместе с руками, генератор tools/build_ultrakill_models.py. Свет кратковременный, не экранный фильтр; частицы — ограниченные визуальные геометрические объекты без Jolt-тел. Звук/анимационный риг/оригинальные ресурсы не заявляются.

## 2026-10-15 — ULTRAKILL 1.2: supplied V1 arms, one-handed viewmodel, instrument HUD
Imported the actual forearm/palm/finger triangles from the user-provided Downloads/v1-ultrakill.zip glTF; source retained under art/v1-reference, untouched original archive. Runtime JSON meshes bake subdivided source texture samples into linear vertex colors. Full body and Python tooling are excluded from portable distribution. Right hand holds every gun; left hand appears briefly on T and retracts after 0.2s. Both clear on V/unload. Weapons now include additional chamber flutes, screws, rails, charge screens, barrel hardware and coil wiring. Walking viewmodel motion is independently vertical-dominant with speed gating.
HUD: shared bounded optional ui.meter style (sidearm/scatter/coil/segments/rank), code-authored cyan silhouettes on translucent bevelled plates, three stamina cells, weapon readiness; score panel appears when scoring. No invented health system. Texture paths must use asset://ui/, not assets/ui/ (checked in real rendered captures). No gameplay branch by mod id in renderer. Existing seven-argument API stays compatible; style validation covered by platform tests. Native test additionally verifies punch retraction, vertical motion, segment count and cleanup.
Release GL/VK five ctest + five gameplay smoke tests passed (ultrakill-v12-{gl,vk}-regression.log). Portable Full passed both renderers including launcher persistent-menu checks; final ZIP variant also passed actual ULTRAKILL smoke on both renderers after final finger pose adjustment. GL screenshots reviewed for all weapons, punch, fire, slide: docs/evidence/ultrakill-v12-*.png. No enemies/waves/doublejump; max3 wall jumps, sparks, muzzle lighting and N charge detonation retained.
Ready C:/NoContent-Portable/NoContent updated preserving unrelated mods/logs/saves. All manifest files match clean source and every ZIP entry checked byte-for-byte. Clean package 20,382,872 bytes (19.44 MiB); NoContent.zip 8,977,648 bytes, SHA256 CEAA3876067BFEB323FA98A0E416FE0E616967839EF7E52AD98B70385B1E6F1F. ULTRAKILL-mod.zip 507,030 bytes, SHA256 0FB3948DAC43BEB62399B565884E68DCB9585CC5916633101C5CF98640690556. Backups: before-ultrakill-v12-20261015; QA and clean: ultrakill-v12-{QA,clean}-20261015. The separate ZIP needs the updated engine/HUD assets; bundled copy is already installed.
