# 3. Совместимость с фактическими NoContent и Doriax

Основание — чтение исходников 2026-10-16. Документы проекта использованы для навигации; выводы проверялись по реализации. Предлагаемые интерфейсы ниже **ещё не существуют**.

## Архитектурная граница

`Lua → ClientBridge → GameplayHost/World → WorldView/DoriaxPhysics → Doriax → Jolt`.

`server/prefabs.json` — декларативные данные C++, а не запускаемый серверный код каждого мода. Текущее клиентское Lua-состояние не является выделенным сетевым сервером. Здесь не обнаружены транспорт, репликация и авторитетный сетевой combat: сетевую совместимость нельзя обещать из-за слова «server» в папке.

| Уровень | Исходники и подтверждённые возможности |
| --- | --- |
| Публичный Lua API | [ClientBridge.cpp](C:/NoContent/src/client/ClientBridge.cpp), [GameplayHost.h](C:/NoContent/src/client/GameplayHost.h) |
| Авторитетные сущности и владельцы | [World.h](C:/NoContent/src/server/World.h), [World.cpp](C:/NoContent/src/server/World.cpp) |
| События/действия | [EventHub.h](C:/NoContent/src/client/EventHub.h), [EventHub.cpp](C:/NoContent/src/client/EventHub.cpp) |
| Игрок, лучи, модели, HUD | [WorldView.cpp](C:/NoContent/src/doriax/WorldView.cpp) |
| Мост физики | [DoriaxPhysics.cpp](C:/NoContent/src/doriax/DoriaxPhysics.cpp), [PhysicsBackend.h](C:/NoContent/src/server/PhysicsBackend.h) |
| Ресурсы папок/ZIP | [ModFileSystem.h](C:/NoContent/src/mods/ModFileSystem.h), [ModRegistry.cpp](C:/NoContent/src/mods/ModRegistry.cpp) |
| Модель/анимация Doriax | [Model.h](C:/Doriax/engine/core/object/Model.h), [MeshSystem.cpp](C:/Doriax/engine/core/subsystem/MeshSystem.cpp), [Animation.h](C:/Doriax/engine/core/action/Animation.h) |
| Хранение сессии | [SessionStore.h](C:/NoContent/src/session/SessionStore.h) |

## Система координат: проверять конкретный мост

**NC-1.** Мир NoContent: Y вверх, единица = метр; комната по X/Z 16×16 м, потолок 5 м; глаза стоящего игрока 1,8 м. Источник: [WorldMetrics.h](C:/NoContent/src/server/WorldMetrics.h). Физическая капсула — 1,9 м высотой, radius 0,28; при приседе — 1,04 м. Массы 72/38 кг заданы намеренно.

**NC-2.** В WorldView направление взгляда: `(sin(yaw) cos(pitch), sin(pitch), cos(yaw) cos(pitch))`; горизонтальное right: `(-cos(yaw),0,sin(yaw))`. При yaw=0 игрок смотрит по +Z, экранное право направлено по −X. Это локальная договорённость контроллера, а не доказательство единой handedness всех подсистем.

**NC-3.** У view mesh базис задан `Quaternion(-right,up,forward)`, `up=right×forward`. Его локальный +X направлен в экранное лево, +Y вверх, +Z вперёд. Для текущего моста Unity camera-space X необходимо согласованно отражать. Doriax Camera в режиме rotation использует forward −Z, но текущий WorldView использует `setTarget`: смешение двух режимов повторит ошибку WASD/зеркалирования.

План преобразования: явно задать матрицу смены базиса H, применять её к позициям, нормалям, tangent handedness, bind matrices и анимационным вращениям. При отражении проверить winding и culling. Для вращения использовать `R'=H R H⁻¹`, а не угадывать знаки компонентов. Unity хранит quaternion x/y/z/w; конструктор Doriax принимает w/x/y/z. Структурированные поля и линейный массив нельзя путать.

Проверять UV по экспортированному изображению и ориентационной тестовой текстуре; универсальный «всегда перевернуть V» не утверждён. Матрицы bind pose содержат важный порядок умножения. В оригинальных иерархиях встречаются scale=100 и вложенные коэффициенты: повторное применение масштаба разрушает модель.

## Масштаб и время

**NC-4.** Unity-настройки оригинала и единицы NoContent различаются; исходные масса/сила не являются SI-калибровкой нового контроллера.

Для будущего профиля: при пространственном коэффициенте `s` метров/u и сохранении времени `v_N=s·v_U`, `a_N=s·a_U`, `g_N=s·g_U`. Масса задаётся отдельно; импульс для требуемого Δv — `J=m_N·Δv_N`. Для Force и Impulse нужны разные преобразования и учёт шага. Глаз 1,8 м остаётся требованием пользователя.

Сопоставление тела даёт разные кандидаты: `1,9/3,5≈0,543` по капсуле; по сериализованной камере высота от низа капсулы около `1,4−(0,25−1,75)=2,9 u`, что даёт `1,8/2,9≈0,621`. CamPositioner/runtime смещают оценку. **Ни один коэффициент ещё не утверждён.** Пример s=0,6 — только P-кандидат: ходьба 9,9 м/с, dash 29,7, slam 60; последний уже превосходит нынешний Lua-лимит Y=30.

Масштаб оружия перед камерой не обязан равняться s. Разницу FOV можно компенсировать для статического кадра множителем `tan(FOV_N/2)/tan(FOV_U/2)` по X/Y при том же Z, но это не заменяет отдельную камеру, клиппинг, освещение и анимации. Компенсация не должна менять физический масштаб мира.

**NC-5.** NoContent фиксирует 60 Гц. В [main.cpp](C:/NoContent/src/main.cpp) Lua fixedUpdate вызывается перед `fixedUpdatePlayer`; затем Doriax выполняет fixedUpdate сцен и Jolt. Глобальное переключение на 125 Гц затронет всю игру; оно не предлагается первым решением. Ввод, фиксированная симуляция и визуальная интерполяция должны иметь разные часы. Сохранить `prepareFixedStep`: он исправляет синхронизацию cached transforms перед Jolt.

## Что реально доступно Lua

Capabilities: world_query, world_physics, player_impulse, player_movement, ui_overlay. Состояние игрока даёт взгляд/глаза/позицию/скорость/ноги, массу, grounded/crouched, ввод и wish, wall_normal. Есть регистрация действий, события, spawn/remove собственных сущностей, чтение физических метаданных, импульсы/скорости, UI label/meter/equip/effect.

Важные ограничения:

| Ограничение | Следствие |
| --- | --- |
| configure_motion: speed 1…15, steering ground 0…30/air 0…15 | Это настройка стандартного steering, не передача полного контроллера |
| player velocity: X/Z ±40, Y ±30 | Некоторые масштабированные движения не проходят валидацию |
| После Lua native steering снова меняет X/Z; gravity factor 1 при подъёме, 2,5 при падении | Удержание dash/slam/импульса не воспроизводится одним set_velocity |
| Прыжок 6,2 и collider/crouch остаются native | Lua не отменяет обычный прыжок/не задаёт jump profile |
| Лучи только от глаз, 0,1…16 м; ближайший hit без normal/subshape/hit region | Нет произвольного origin для монеты, ricochet и swept projectile |
| query_radius — поиск центров сущностей, максимум 32 ответа | Не физический overlap формы и не надёжная видимость |
| wall_normal из четырёх осевых лучей длиной 0,62, возвращает обратную ось | Это приближение, не настоящая нормаль поверхности; mod-owned тела исключены |
| Ground support — один центральный ray и normal.Y>0,55 | У края/на ступени нужна проверка устойчивости, не считать полноценным character support |
| World по умолчанию 64 сущности, contact routing 128 слотов | Тысячи гвоздей/пил как отдельные prefab-тела не помещаются |
| Скорости сущностей по каждой оси ≤50; импульсы ≤10000 | Проектильный профиль обязан учитывать лимиты |
| physics events — begin/end и пары/kind, без точки/нормали/времени удара | Недостаточно для точного parry, decal и удара по части тела |
| API world_physics допускает импульс/скорость чужим объектам; remove/position/color защищены владельцем | Урон и уничтожение чужих целей требуют отдельного контракта, не ослабления ownership |
| view_mesh ≤3 МиБ, ≤24000 RGB-вершин, координаты ±2 | ≤8000 треугольников; нет UV, нормалей, submesh/material/кости |
| equip_model пересоздаёт модель, один владелец/набор; motion/bob/offset native | Переключение тысяч baked-поз не является правильной анимацией |
| HUD ≤8 виджетов на владельца/128 суммарно; layout/styles и Arial заданы C++ | Нельзя сделать произвольный original HUD одним Lua-скриптом |
| effect только flash/sparks/clear с фиксированными параметрами | Нет общего particle/tracer/decal/audio/hitstop API |
| Session не хранит произвольное Lua combat/style состояние | HP, freshness, заряды теряются/сбрасываются без нового persistence-контракта |

Lua имеет 8 МиБ/мод, 128 МиБ суммарно, 100000 инструкций/вызов и 128 команд; существуют дополнительные frame budgets 1M/512 и лимиты событий. io/os/require/произвольный native доступ не открыты. Нельзя обойти отсутствие рендера, запустив DLL из sandbox. Модульность нескольких Lua-файлов тоже потребует разрешённого loader, если выбранный дизайн на неё опирается.

## Матрица подсистем

Классы: **A** — существующий Lua; **A≈** — только приближение; **B** — расширение NoContent/его API, отдельное разрешение; **C?** — возможная работа в Doriax после доказанного ограничения; **X** — недоступно текущему моду.

| Подсистема | Сейчас | Разумная граница будущей реализации |
| --- | --- | --- |
| V, ввод, intro, cleanup | A | Сохранить текущую изоляцию и Q |
| Заряды/таймеры/варианты | A | Lua-правила на фиксированном времени |
| Точный dash/slide/air momentum | A≈/B | Lease контроллера, команды в единой фазе до Jolt |
| Wall jump на произвольных стенах | A≈/B | Настоящие surface normals/support queries |
| Slam, cling, dash jump, storage | A≈/B | Контролируемый jump/gravity/state/input consumption |
| Knockback при crouch 38 кг | A | Импульсы с реальной массой, не подмена для гравитации |
| Hitscan из текущей камеры | A | Ограниченная дальность; не multi-hit |
| Ricochet/coin/multi-hit rail | X/B | Произвольный origin, normal, фильтры, target metadata |
| Физические pellets/cores | A≈/B | Для полноценной системы — projectile service и sweeps |
| Parry/projectile boost | X/B | Времена контактов, ownership смена, damage callbacks |
| HP/Hard Damage/кровь | Lua-таблица A≈; интеграция X/B | Общий авторитетный combat и read-only snapshot |
| Freshness/combo/score | A для математики | Нужны достоверные combat events; нынешние cube points — отдельный sandbox score |
| Итог уровня/P-rank | A≈/B | Сценарий/цели/финиш/рестарты/persistence; не автоматически в sandbox |
| Магниты/пилы/цепи электричества | A≈/B | Target/projectile registry, collision/filter queries, бюджеты |
| Whiplash | A≈/B | Типы целей, sweep, tether render, режимы движения и Hard Damage |
| Rocket riding/Firestarter | X/B | Контроллер, attach/detach, surface state, эффекты |
| Точный вид оружия с UV | X/B | Viewmodel resource bridge к существующему Model |
| Скелетные руки/клипы | X/B, C? | glTF skins/animations уже есть в Doriax; совместимость проверить |
| Отдельная проекция оружия | X/B, C? | Scene/camera layer + корректная композиция/depth |
| Персональный HUD/звук/частицы | A≈/B | Безопасные ресурсы внутри мода, ручки, anchors, аудио/FX |
| Папка/ZIP для будущего glTF | X/B | VFS callbacks/GLB embedded; не случайный временный unpack |
| Сохранение combat/style | X/B | Версионированные ограниченные данные, миграция и валидатор |
| Enemy AI/волны | Не разрешены продуктово | Исследование не отменяет прежний запрет пользователя |

## Что Doriax уже умеет и что ещё не доказано

`Model::loadGLTF`, `getBone`, `playAnimation`, `resetToBindPose`, Animation crossfade и MeshSystem skin bindings присутствуют в C++. Загрузчик читает JOINTS_0, WEIGHTS_0 и inverseBindMatrices; RenderSystem имеет обновление bone buffers. Camera поддерживает perspective/FOV/framebuffer, Engine — scene layers. PhysicsSystem предоставляет доступ к действующему Jolt world.

Это **не доказательство**, что готовый Unity-exported rig заработает без интеграции. Нужны проверки нескольких skins, порядка joints, cubic interpolation/ресемплинга, лимитов GPU, shader variants, OpenGL/Vulkan, unload и ZIP/VFS. В нынешнем наборе shaders видны простые mesh/UI варианты; пригодность для skinning/нужных материалов не проверена исполнением. Нельзя сначала обещать отсутствие любых изменений Doriax, а затем молча менять его.

## Рекомендуемые границы предложенного API — P, не код

| Контракт | Что обязан обеспечивать |
| --- | --- |
| Player control lease | Исключительное владение, профиль гравитации/прыжка/скоростей, применение в одной фазе, атомарный reset при unload |
| Query service | Arbitrary origin, ray/sphere/capsule cast, true normal, distance, filters, устойчивый ID hit part, bounded multi-hit |
| Viewmodel service | Модовая VFS, glTF/GLB, материалы, slots правой/левой руки, sockets, клипы и события; состояние отдельно от world physics |
| Combat/projectile service | Валидируемый урон/flags/source, hit/parry lifecycle, pooled sweeps, принадлежность и согласие чужих целей |
| HUD/FX/audio service | Модовые ресурсы, защищённые ручки и лимиты; данные интерфейса только из подтверждённого состояния |
| Mod persistence | Схема/версия/лимит размера, миграция и ясные правила reset transient состояний |

Предпочтение — расширять адаптер NoContent, используя существующий Doriax. Если изменение любого C++ по-прежнему запрещено, ограничиться A/A≈ и заранее назвать отличия; полноценный визуальный перенос при текущем API технически недоступен.
