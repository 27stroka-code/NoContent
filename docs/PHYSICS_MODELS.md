# Каталог Physics Lib v0

## Единицы и общие правила

SI: длина m, масса kg, время s, сила N, момент N·m, энергия J,
плотность kg/m³, площадь m², напряжение Pa, угол rad. Y направлен вверх.
Quaternion `w,x,y,z`; координаты мира локальные относительно origin.
Параметры нормируются и проверяются сервером; точные диапазоны и defaults
публикует `nc.physics.get_definition(id)`.

| Модель | Реализация | Цена / предел применимости |
|---|---|---|
| `core:rigid_body` | Адаптер Jolt; уже неявно есть на каждом теле | Цена solver зависит от контактов/островов |
| `core:coulomb_friction` | Адаптер существующего solver Jolt | Не добавляет отдельную силу |
| `core:impact` | Анализ контакта, относительной энергии и оценки импульса | O(числа точек manifold), не точный multi-contact solver |
| `core:spring_damper` | Distance spring Jolt | Частота и damping ratio; собственный force solver отсутствует |
| `core:damage_accumulation` | Энергетическая игровая модель panel damage | Один box, локальная Z-нормаль, до 9 зон |
| `core:brittle_fracture` | Та же damage-модель + замена коллайдеров | Статическая закреплённая неармированная прямоугольная панель |
| `core:buoyancy` | Архимед + submerged shape query Jolt | Горизонтальная бесконечная поверхность; не fluid solver |
| `core:fluid_resistance` | Линейный/квадратичный drag × wet fraction | O(числа примитивов), без течения вокруг mesh |
| `core:aerodynamic_drag` | Динамическое давление, Cd и проекция | Явно заданный Cd, приблизительные compound площади |
| `core:aerodynamic_lift` | Заданный CL / линейная поляра с простым stall | Заданная поверхность; не CFD и не автоматический анализ mesh |
| `core:plastic_deformation` | Только контракт, supported=false | Нет backend постоянной деформации |
| `core:soft_body`, `core:rope`, `core:cloth` | Точки расширения, supported=false | Нужен geometry/state backend |
| `core:thermal`, `core:pressure_gas`, `core:advanced_fracture` | Точки расширения, supported=false | Тепловой, газовый, FEM/peridynamics solver отсутствует |

Fixed, point, distance, hinge, slider и моторы доступны через `create_joint`.
Breakable — свойство нагрузки связи, не отдельный таймер и не формула Lua.

## Материалы

Плотность, трение, restitution и breakable читаются из Materials Lib.
Масса динамического тела `m = density × volume`, если нет явного mass override.
Инерция и COM выводятся Jolt из физических shapes, не из визуального mesh.
Все compound части пока используют общий effective density и материал.

`physics.mechanics` — необязательные SI-поля:

| Поле | Единица | Проверка Materials Lib |
|---|---|---|
| young_modulus | Pa | >0, до 1e13 |
| poisson_ratio | 1 | 0..0.499 |
| tensile_strength / compressive_strength / yield_strength | Pa | >0, до 1e13 |
| fracture_toughness | Pa·sqrt(m) | >0, до 1e13; текущая panel-модель не использует |
| fracture_energy | J/m² | >0, до 1e13; модель ограничивает свой override до 1e9 |

При отсутствии E/растяжения/сжатия/Gc damage не назначается:
`material_mechanics_required`. Можно передать явные SI-параметры модели;
поле существующего материала имеет приоритет. Данных по умолчанию для
«настоящего бетона» нет. Hardness 0..1 не преобразуется в Pa.
Poisson и toughness хранятся, но v0 не вычисляет на их основе 3D трещины.
Если live-обновление убрало необходимые SI-данные, назначенная damage-модель
приостанавливается с model_inactive; отсутствующая прочность не означает ноль.
Drag/CL и свойства соединений задаются отдельно, поскольку зависят от формы
и крепления; thermal properties пока требуют будущего расширения.

## Rigid и contact

Jolt решает `F=ma`, `J=Δp`, вращение по тензору инерции, контактное трение,
restitution, сон, CCD, кинематические/статические/динамические тела.
Friction combines как геометрическое среднее, restitution — максимум,
как в существующем Materials Lib контракте. Стандартное трение/гравитация
не требуют назначения модели.

Rigid defaults: gravity_factor=1, damping=.05/s, CCD=true,
max_linear_speed=500m/s, max_angular_speed=100rad/s, sleeping=true.
Quality fast/standard/advanced задаёт 4/1, 10/2, 20/4 velocity/position
итераций Jolt на выбранном теле. Это solver quality, не число обломков.
Явные mask/category 16-bit дополняют прежние broadphase layers и фильтруют
пары при narrowphase. Проверяются оба направления masks.

Источник: [Jolt Architecture](https://github.com/jrouwe/JoltPhysics/blob/master/Docs/Architecture.md).

## Анализ удара

`relativeVelocity` — относительная скорость точек контакта A−B,
normal направлена A→B. Скорость сближения `vn=max(0,dot(vrel,n))`.
`vt=vrel−vn*n`. Для dynamic используется `1/m`, для static/kinematic — 0.

`mu = 1 / (invMassA + invMassB)`;
`En = .5 * mu * vn²`;
`Eavailable = En * (1−e²)`;
`Faverage = Jnormal / contact_duration`.

Это оценка доступной диссипации нормального относительного движения,
а не вся кинетическая энергия снаряда и не доказательство её передачи панели.
Влияние вращения учтено в скорости точки и Jolt-estimate, но reduced mass
здесь поступательная: сильное вращение/сложное закрепление ухудшает оценку.
В отчёте normal_impulse — сумма **оценённых** Jolt impulse всех точек manifold.
Первый contact point используется как представитель локализации повреждения;
contact_points передаёт число точек, не полный сетевой manifold.

`OnContactAdded` вызывается до solver. Поэтому применён
`EstimateCollisionResponse`, а не выдуманный «точный Jolt impulse».
Он приближён для нескольких одновременных контактов.
`aggregate_step_momentum_change` отдельно измеряет `m*(v_after−v_before)`
для тела за весь шаг: туда входят гравитация, другие контакты и связи.
Это нельзя выдавать за импульс одной выбранной пары.

Технические источники:
[ContactListener.h](https://github.com/jrouwe/JoltPhysics/blob/master/Jolt/Physics/Collision/ContactListener.h),
[EstimateCollisionResponse.h](https://github.com/jrouwe/JoltPhysics/blob/master/Jolt/Physics/Collision/EstimateCollisionResponse.h).

## Ограниченная damage/fracture модель

Это **не строительный расчёт** и не предсказание пробития железобетона.
Панель — один box, толщина вдоль локальной Z, удар близок к нормали
`abs(dot(n,localZ)) >= .8`. Арматура не моделируется. Ширина/высота/толщина,
ячейки, материал и опоры задаются явно.

В ячейке ширины w, высоты h, толщины t:

```
A = min(w*h, projected_impact_area), не меньше 1e-6 m²
τ = max(fixed_dt, contact_duration)
F = Jnormal / τ
σc = F / A
σt = support_coefficient * F * min(w,h) / (max(w,h) * t²)
ratio = max(σc/compressive_strength, σt/tensile_strength)
Ethreshold = Gc*2*(w+h)*t + tensile_strength²/(2*E)*(w*h*t)
             + .5*compressive_strength*.003*A*t
Edamage = damage_fraction * Eavailable
weakening = max(.2, 1−.5*damage)
Δdamage_i = max(0, ratio/weakening−1)*Edamage/Ethreshold*weight_i/sum(weights)
damage_i = min(1, damage_i + Δdamage_i)
```

Временной интервал здесь — средняя нагрузка шага, не измеренная длительность
микроскопического удара. Площадь — проекция физического примитива,
не Hertz contact patch. Коэффициенты `.003`, damage_fraction и опоры являются
явными игровыми приближениями, требующими калибровки. Dimensionally consistent
не означает физически достоверный бетон. Изменение dt меняет оценки силы.

Опоры clamped=.2, simply_supported=.3, free=0 в bending оценке.
Это не построение гибкой панели на физических опорах. Free разрешено
для анализа damage, но не для статической fracture замены.
Положение удара определяет распределение: fast — ближайшая зона,
standard — bilinear, advanced — Gaussian. Геометрическое разрешение задают
cells_x/y (1..3), независимо от quality и визуальной детализации.

При `max_damage >= crack_threshold` публикуется cracked; при 1 сервер
заменяет панель сеткой предопределённых prefab. Одна выбранная зона становится
dynamic, остальные static. Параметры static_fragment/dynamic_fragment обязательны,
геометрия проверяется до назначения. Статическая панель удаляется целиком;
последующая геометрия действительно содержит отделяемую ячейку.
Повторное дробление оставшихся ячеек в v0 не включается автоматически.
Трещины/зоны передаются клиенту. В physics_exam они рисуются модом через
существующий set_region: тёмные тонкие ветвящиеся линии на поверхности бетона,
без коллайдеров и свечения. Общий shader трещин не добавлен.

Обломок получает не больше `sqrt(2*m*Erelease)` импульса, где
`Erelease=.1*Edamage`; остальная энергия не моделируется упругим отскоком
панели. Это ограниченный release budget, не точная энергетическая эволюция.
Масса всех ячеек соответствует заменённой панели при одинаковом материале.
По умолчанию `fragment_pattern="cell"` сохраняет прежнее поведение: до 9 частей.
Дополнительный `edge_chips` делит отделяемую ячейку на 3×3: крупный центр
и восемь меньших частей по краям. `border_fraction` (0,08..0,3; default 0,15)
задаёт ширину краёв. Для ячейки W×H×T проверяются пять prefab:

| Параметр | Размер | Движение |
|---|---|---|
| `static_fragment` | W×H×T | static |
| `dynamic_fragment` | W(1−2r)×H(1−2r)×T | dynamic |
| `chip_corner_fragment` | Wr×Hr×T | dynamic |
| `chip_edge_x_fragment` | W(1−2r)×Hr×T | dynamic |
| `chip_edge_y_fragment` | Wr×H(1−2r)×T | dynamic |

Все части — реальные тела с непересекающимися начальными объёмами. Их материал
наследуется от панели. Бюджет энергии отделения распределяется по массе;
боковой разлёт мелких частей не добавляет кинетическую энергию.
Событие `fracture` содержит `detached_fragments`, `detached_mass`, `release_energy`
и координаты отверстия `x/y/z`. Мод может вызвать `nc.ui.effect("debris_dust",
x,y,z,r,g,b)` для пыли: это пакетные прозрачные частицы, без источника света
и без физических тел. Пыль сама по себе ничего не разрушает.

Для edge_chips до 17 частей, общий World-budget 64; при нехватке мест публикуется
fracture_budget_exceeded без удаления панели. TTL 1..120s, default15s,
сохраняется вместе с сессией.

### Поверхностные сколы до пробития

Необязательный `spall_threshold` (0 отключает, default 0; иначе 0..0,99)
включает промежуточное разрушение для edge_chips. Полное разрушение при damage=1
имеет приоритет. В полигоне threshold=0,6, crack_threshold=0,25.
Доля толщины слоя `spall_depth_fraction` default 0,4 (0,15..0,75).
`spall_energy_fraction` default 0,15 (0..1) расходует эту долю release budget.
Для выбранной ячейки W×H×T, r=border_fraction, d=T*spall_depth_fraction:

| Параметр | Размер | Движение |
|---|---|---|
| `spall_backing_fragment` | W×H×(T−d) | static |
| `spall_center_fragment` | W(1−2r)×H(1−2r)×d | static |
| `spall_corner_fragment` | Wr×Hr×d | dynamic |
| `spall_edge_x_fragment` | W(1−2r)×Hr×d | dynamic |
| `spall_edge_y_fragment` | Wr×H(1−2r)×d | dynamic |

Заменённая ячейка содержит закреплённую основу, закреплённую центральную
поверхность и восемь отслаивающихся краевых частей. Это геометрическое
приближение поверхностного скола, не расчёт реальной траектории трещин.
Полный объём и масса не дублируются; слой снимается с той стороны, куда пришёл
удар. Основа остаётся физической преградой. До 18 частей при сетке 3×3;
действует тот же общий budget и TTL отделённых тел.

Публикуется `spall` с hole=0, zone, max_damage, detached_fragments,
detached_mass, release_energy и x/y/z центра зоны. `damage` дополнительно
сообщает x/y/z точки контакта; мод использует их для рисунка трещин.
Геометрические рецепты и threshold нельзя менять у уже назначенной модели:
удалите и назначьте модель заново, чтобы все prefab прошли проверку размеров.
Как и при полном разрушении v0, оставшиеся части автоматически не получают
новые damage-модели. Для дальнейших ударов мод должен назначить модели
подходящим панелям. В полигоне каждый вариант содержит один запуск куба.

## Разрушаемые связи

Реакция связи вычисляется из solver lambdas: линейный импульс/dt и угловой
импульс/dt. Если превышен break_force или break_torque, сервер удаляет связь
и публикует joint_broken. Нулевой порог отключает соответствующую проверку.
Hinge/slider reaction использует результирующую оценку компонент limits/motor;
это не вычисление напряжения отдельного болта или усталости сварки.

## Вода и воздух

Плавучесть: `Fb = −ρ * Vsub * gravity`, приложена к центру плавучести,
поэтому Jolt получает также момент. Вода определена плоскостью Y=water_level.
Текущий GetSubmergedVolume точен/адекватен для базовых boxes/spheres;
другие convex формы и их центры могут использовать bounding-box приближение.
Нормализация submerged fraction сохраняет полный истинный объём shapes.
Визуальная вода не создаёт плавучесть автоматически.

Drag: `v = velocity−flow`, `F = −normalize(v)*(b*|v| + .5*ρ*Cd*A*|v|²)`.
Для воды сила умножается на погружённую долю, для воздуха — на сухую при
назначенной водной модели. Квадратичная часть следует уравнению сопротивления;
линейный член b имеет единицу kg/s и по умолчанию равен 0.
Сила ограничивается `m*|v|/dt`, чтобы один dissipative шаг не развернул поток.
Это защищает от одной явной неустойчивости, но не делает грубый dt точным.

`area=0` выбирает проекцию: box — сумма площадей граней с |dot|,
sphere — πr², cylinder — caps+sides; ориентация учитывается. Для compound
проекции складываются без occlusion/union: возможна переоценка площади.
Cd выбирает автор, он не выводится из произвольной модели.

Lift: `L=.5*ρ*|v|²*A*CL`, направление — нормаль поверхности, спроецированная
перпендикулярно потоку. Normal/chord заданы локальными ортогональными осями,
offset задаёт точку приложения и момент. Можно явно задать CL или включить
`CL=clamp(lift_slope*alpha, ±max_cl)`; при stall_angle применяется
post_stall_factor. Симметричная/реверсивная поляра — игровое приближение,
не экспериментальная модель конкретного крыла. Нет автоматической оценки CL.

Источники:
[NASA Drag Equation](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/drag-equation/),
[NASA Drag Coefficient](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/drag-coefficient/),
[NASA Dynamic Pressure](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/dynamic-pressure/).

## Контракты без реализации

Plastic deformation объявляет young_modulus, yield_strength, hardening_modulus,
max_plastic_strain. Будущий backend должен различать elastic/plastic strain,
накопленную остаточную геометрию, предел применимости и её репликацию.
Сейчас supported=false: изменение restitution не используется как подмена.
Остальные P2 ID резервируют extension point IPhysicsModel/ModelState и
versioned snapshots, но **не являются завершёнными стабильными схемами**
cloth vertices, thermal regions или FEM mesh. Их нужно определить вместе
с конкретным backend до объявления стабильной версии.
