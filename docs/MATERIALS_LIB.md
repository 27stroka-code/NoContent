# Materials Lib — NoContent

Реализованный экспериментальный API **v0**, C++17 / Lua 5.4. Это общий реестр
физических и визуальных материалов, а не отдельный мод и не второй рендерер.
После проверки всего контракта API можно стабилизировать как v1; обязательство
четырёхлетней совместимости для экспериментального интерфейса пока не вводится.

## Что уже было в проекте и что расширено

- `ModRegistry` загружает папки/ZIP, префабы, физические коллайдеры и ресурсы.
- `ClientBridge` предоставляет изолированные Lua VM, capabilities и unload.
- `World` хранит сущности и обращается к единственному `PhysicsBackend`.
- `DoriaxPhysics` использует существующий Jolt; новой симуляции нет.
- Doriax Material/TexturePool поддерживает PBR, нормали, alpha и эмиссию.
- Surface SDK уже описывает линейный PBR fallback и безопасный цветовой hook.
- `WorldSceneCapture` передаёт реальную геометрию/материалы в World GI.

Materials Lib расширяет эти компоненты. `SurfaceMaterial` теперь определён в
общем `materials/MaterialTypes.h`; старые `materials/*.json` Surface SDK
продолжают читаться без миграции. Старые префабы и моды, не назначающие новый
материал, сохраняют прежние цвета, текстуры, массу и параметры контакта.

## Архитектура и время жизни

`World` владеет одним `materials::Registry` на сессию. Базовые определения:
`core:concrete`, `core:wood`, `core:steel`, `core:glass`, `core:rubber`,
`core:emissive_panel`. Также доступны `core:mirror`, `core:polished_metal`,
`core:glossy_paint`, `core:rough_concrete`, `core:matte_wood` и `core:ultra_black`.

Definition содержит ID, владельца, авторскую `version`, монотонную runtime
`revision`, независимые `physics` / `visual`, небольшие метаданные и безопасный
shared handle ресурсной файловой системы. Registry возвращает **значения**:
изменение полученной Lua-таблицы само по себе ничего в мире не меняет.

Entity хранит Instance: ID и разреженные Overrides. Назначение не создаёт новую
запись реестра. Подготовленный снимок эффективных свойств принадлежит сущности;
указателей в удаляемые элементы реестра нет. Изменения публикуются на основном
потоке, вне задач Jolt. Визуальная ревизия отделена от перемещения объекта.

Максимум: 64 определения от одного мода, 512 в сессии вместе с базовыми.
Неизвестный корректный ID при назначении разрешён и использует `core:concrete`.
Запрошенный ID сохраняется; `get_material` сообщает `fallback=true`. Если мод
позднее зарегистрирует этот ID, зависимые объекты обновятся автоматически.

## Единицы и формат

- Геометрия — метры; плотность — **кг/м³**, масса — **кг**.
- Трение и упругость — 0..1; визуальная roughness никак не меняет friction.
- Hardness / fracture resistance — нормированные 0..1 данные для будущих модов.
- `base_color` — RGB **в линейном пространстве**, каждый канал 0..1.
- `emissive_color * emissive_strength` — линейная HDR-эмиссия, итоговый канал
  0..10000. Это существующие условные единицы радианса NoContent, не люмены.
- Opacity, roughness, metallic, alpha cutoff — 0..1. Ползунок или подпись
  представляют roughness как 0–100%. У `core:concrete` значение 0.12, у
  `core:wood` 0.10. Roughness изменяет ширину блика и чёткость отражения.
  Поглощение света определяется цветом и металличностью материала.
- `alpha_mode`: `opaque`, `mask`, `blend`. Opaque игнорирует opacity; у mask
  отсечение по alpha cutoff, у blend обычная прозрачность.
- Плотность .001..100000. Масса по плотности и геометрии ограничена 1e10 кг;
  явный object override `mass` — .001..10000 кг. Это технические пределы,
  большие массы не рекомендуются для обычной игры.

```lua
-- В актуальной сборке регистрация материала своего мода доступна без отдельного capability.
assert(nc.materials.register({
    experimental_version = 0, -- можно опустить в этой версии API
    id = "examplemod:rubber", version = 1,
    physics = {
        density = 1100, friction = .95, restitution = .85,
        hardness = .3, fracture_resistance = .4,
        breakable = true, fracture_group = "elastic"
    },
    visual = {
        color_space = "linear", base_color = {.08, .08, .09},
        roughness = .9, metallic = 0,
        emissive_color = {0, 0, 0}, emissive_strength = 0,
        opacity = 1, alpha_mode = "opaque", alpha_cutoff = .5,
        double_sided = false,
        base_color_texture = "textures/rubber.png",
        normal_map = "textures/rubber_normal.png"
    },
    metadata = {description = "Rubber for example props"}
}))
```

Все поля кроме `id` имеют defaults: физика бетона и нейтральный белый PBR.
Неизвестные поля, числовые строки, NaN/Infinity, неверные диапазоны и пути
отклоняются. У metadata максимум 16 строковых ключей/значений: 64/256 байт.
Нельзя подменить namespace чужого мода или `core`.

## Lua API

Ошибка возвращается как `nil, "error_code"`; VM не падает от неверного аргумента.
Успешная операция изменения возвращает `true`. Операции входят в обычные лимиты
команд и памяти Lua, ошибки движка не маскируются под успешный результат.

| Вызов | Результат |
|---|---|
| `nc.materials.register(definition)` | Создать материал своего namespace |
| `nc.materials.update(definition)` | Полностью заменить своё существующее определение |
| `nc.materials.remove(id)` | Удалить своё определение; пользователи получат fallback |
| `nc.materials.get(id)` | Копия определения или `nil, "unknown_material"` |
| `nc.materials.exists(id)` | Boolean |
| `nc.materials.list()` | Массив определений в порядке ID |
| `nc.entity.set_material(entity, id[, overrides])` | Назначить материал; прежние overrides сбрасываются |
| `nc.entity.get_material(entity)` | Эффективное определение с `id`, `resolved_id`, `fallback`, `mass`, `volume` |
| `nc.entity.set_material_overrides(entity, overrides)` | Изменить указанные overrides; `{}` снимает все |
| `nc.entity.clear_material(entity)` | Вернуть физику и визуальные свойства префаба |

Без материала `get_material` возвращает `id=""`, `resolved_id=""`, массу/объём;
не создаёт фиктивное определение для старого префаба.

### Отражения сцены

Непрозрачные материалы Materials Lib включают экранные отражения, когда в
сцене есть достаточно гладкая отражающая поверхность. В расчёте используются
видимые глубина, нормали и освещённый цвет сцены. При промахе луча сохраняется
штатное освещение материала. Для непрямого света у очень шероховатых металлов
используется широкий блик, приближённый из текущей пробы GI.

Legacy оставляет прямые блики и штатную подсветку. Low, Medium, High и Ultra
увеличивают разрешение буфера лучей и число шагов. Auto и Modern используют
качество Medium. Для запуска с конкретным качеством доступен параметр
`--reflection-quality off|low|medium|high|ultra`. Данные об объектах за кадром и
за видимыми поверхностями недоступны SSR.

```lua
local entity = assert(nc.spawn("examplemod.cube")) -- используйте реальный ID префаба
assert(nc.entity.set_material(entity, "core:steel", {
    visual = {base_color = {1, .03, .03}, roughness = .4},
    physics = {mass = 12, friction = .6}
}))
local effective = assert(nc.entity.get_material(entity))
print(effective.id, effective.mass)

local own = assert(nc.materials.get("examplemod:rubber"))
own.visual.roughness = .6
assert(nc.materials.update(own)) -- остальные значения берутся из полученной копии
assert(nc.entity.set_material_overrides(entity, {})) -- убрать все overrides
```

Примечание: префабы используют существующий синтаксис `mod.prefab`, материалы —
новый `mod:material`.
`update` — полная замена, а не patch. Для изменения одного свойства сначала
получите определение. `owner`/`revision` в копии информационные и не дают прав.

Overrides.physics: density, mass, friction, restitution. Mass имеет приоритет
над density; эффективная density получается как mass/volume. Overrides.visual:
base_color, roughness, metallic, opacity, **emission** (готовый HDR RGB).
Нет отдельного состояния нагрева/намокания: его пока хранит мод и переводит в
нужные overrides. Изменение visual overrides сохраняет ранее заданные physics
overrides; пропущенные поля не меняются. Пустая таблица `{}` снимает все overrides.

## Ownership, unload и ресурсы

В актуальной Windows-сборке register/update/remove доступны для собственного пространства имён. Чтение общедоступно. Прежние сборки могут требовать `materials` в манифесте.
Назначать материал можно своим сущностям; `world_physics` даёт существующие
расширенные права изменения чужих объектов. `world_query` позволяет их читать.
Любой мод может использовать публичный материал другого мода. Если нужна
гарантия его наличия, укажите dependency в manifest.

На unload/отключении/ошибке VM определения владельца удаляются. Собственные
сущности убирает существующий World; чужие пользователи материала получают
fallback и сохраняют свои overrides. Снимки, текстуры и shader packages держат
безопасные handles; GPU/resource caches живут до конца сцены. Чужое определение
нельзя обновить или удалить. Незавершённая регистрация не публикуется.

Ресурсы — относительные пути **внутри мода**, одинаково для папки и ZIP:
`textures/...` и `visual.surface_resource="materials/sample.json"`.
Доступ к внешней файловой системе не открывается; абсолютные пути, `..`, `\\`,
NUL и альтернативные streams отвергаются. При регистрации текстура должна
читаться и занимать не более 8 MiB. Ошибка декодирования/размер свыше 8192
при рендеринге даёт текстурный fallback с записью в лог.

Повторное чтение уже декодированной текстуры из файла каждый кадр не происходит.
Редактирование PNG на диске требует перезапуска сессии; это не live texture reload.

## Физика

Объём берётся из существующих box/sphere/cylinder коллайдеров: составные части
суммируются. Это объём физической аппроксимации, не интеграл визуальной сетки;
перекрывающиеся части считаются аддитивно. Default mass = density * volume.

Jolt обновляет массу и тензор инерции без пересоздания body, сохраняет BodyID,
положение, вращение, линейную/угловую скорость и состояние сна. Новые контактные
коэффициенты применяются к последующим физическим шагам. Геометрия, тип тела,
гравитация и коллизии не меняются. Static/kinematic bodies не превращаются в
dynamic от назначения плотного материала.

Комбинирование в реальном Jolt: `sqrt(frictionA * frictionB)` и
`max(restitutionA, restitutionB)`. Это совпадает с прежними defaults Jolt.
Альтернативный PhysicsBackend должен явно поддержать `setMaterialProperties`;
при его отсутствии назначение, требующее изменения физики, отклоняется.

Hardness, breakable и fracture_group **не запускают разрушение**. Это данные
для последующего разрушительного/повреждающего API. Здоровье сущностей и
существующие модовые damage-правила этой библиотекой не меняются.

## Что действительно отображается

Единый `MaterialRenderer` передаёт обоим бэкендам линейный base color,
metallic/roughness, emissive, alpha mode/cutoff/opacity, face culling и текстуры
base color / normal / metallic-roughness / emission / occlusion через Doriax.
Старый `nc.set_color` остаётся sRGB-tint и умножается после преобразования
в линейное пространство. Назначение библиотечного материала заменяет материал
всех частей объекта; индивидульные материалы submesh пока не адресуются из Lua.

`surface_resource` подключает существующий Surface SDK **только для fragment
colour hook**. Проверки ABI, fingerprints, GPU compilation и PBR fallback
сохраняются. Максимум 128 различных shader packages за жизнь сцены; далее PBR
fallback. Пакет не может изменить произвольные bindings, геометрию или BRDF.

WorldSceneCapture видит тот же PBR fallback, включая текстуры, double-sided,
alpha и emission; смена материала отмечается materialChanged, а не перестройкой
геометрии. Существующий GI решает область/бюджет пересчёта. Камера не получает
дополнительного глобального сброса от Materials Lib.

Ограничения: glass — alpha blending, **без преломления и физической трансмиссии**;
прозрачные поверхности наследуют ограничения сортировки и теней Doriax. Normal
map требует подходящих UV/нормалей и возможностей существующего mesh shader.
Эмиссия делает поверхность светящейся и попадает в World GI; она **не создаёт
автоматически точечную лампу** и не гарантирует мгновенное непрямое освещение.
Произвольный эффект custom shader не переводится автоматически в GI — для GI
автор задаёт корректный PBR fallback.

Дополнительное ограничение нынешнего GI transport: normal map учитывается
растеризатором, но GI использует геометрические нормали. Alpha-материалы
передаются в контракт сцены, однако legacy transport исключает их из расчёта
вместо физически корректного прохождения/преломления света; в лог попадают
`normal_map_geometric_fallback` / `alpha_transport_unavailable`. Поэтому
«параметры дошли до GI» не означает полноценный GI для стекла.

## Сохранение

В `session.json` сущность хранит optional `material`: ID + sparse overrides.
Старые сохранения читаются без этого поля. Определения и ресурсные пути не
дублируются в сохранении: мод регистрирует их при загрузке. Пока определения
нет, восстановленный объект использует fallback; после регистрации обновляется.
Никакие пользовательские сессии не переписываются при установке библиотеки.

## C++

`world.materials().get/exists/list` возвращают снимки. Используйте
`world.registerMaterial(definition, owner, replace)`, `world.setMaterial(...)`,
`world.removeMaterial(...)`, `world.removeMaterials(owner)` для публикации вместе
с обновлением живых объектов. Эти методы возвращают `const char*` ошибки или
`nullptr` при успехе; ошибка доступна без временных/висячих string references.
`materials::Registry` можно независимо тестировать без графики и Lua.

## Проверка и следующий этап

Автоматические сценарии: `nc_materials_lib`, `tools/test_materials_native.py`.
Список **фактически запущенных** проверок и логи — в
`docs/evidence/materials-lib/VALIDATION.md`. Не путать headless tests с GPU QA.
`examples/materials_lib_v0` — настоящий независимый тестовый мод. Его можно
скопировать/упаковать в mods и включить в отдельной сессии; автоматически в
пользовательские сессии он не добавляется.

Следующий этап: per-submesh overrides, контролируемое обновление текстур,
контракт модового разрушения/нагрева, профили физических материалов по типам
контакта, затем стабилизация и миграционные гарантии v1. Clustered lighting и
новые алгоритмы GI не являются частью Materials Lib.
