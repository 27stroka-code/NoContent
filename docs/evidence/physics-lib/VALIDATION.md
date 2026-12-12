# Physics Lib — validation, 28.10.2026

Экспериментальная v0. Измерения проверяют реализацию и контрольные случаи;
они не сертифицируют физическую достоверность разрушения настоящего бетона.

## Методика

`tests/physics_lib_tests.cpp` исполняется без графики на настоящем Jolt,
через тот же JoltAccess, который используется в игре. Никаких поддельных
контактов для wall cases. Отдельные pure-model тесты проверяют формулу lift
и реакцию на отсутствие механических данных материала.

315 assertions, в том числе реальные численные сравнения, lifecycle и API.
Полные regression CTest-наборы: 30 тестов в каждой Release-сборке GL/Vulkan.
Их имена/результаты сохранены в `ctest-gl.log`, `ctest-vk.log`.
Сборка C++17 MSVC VS2022, RTX3060; Windows. Linux и старый Pentium в этом
изменении не проверялись. Битовая межплатформенная детерминированность не заявлена.

## Численные результаты

| Случай | Получено / критерий |
|---|---|
| m=2kg, F=4N, 1s | Δv=2m/s, допуск .02 |
| J=2N·s после этого | Δv=1m/s, допуск .02 |
| Куб 1m, m=2kg, Mz=2N·m, 1s | ωz≈6rad/s, допуск .12 |
| Два m=2kg, скорости 3 и −1m/s, e=0 | После контакта ≈1 и 1m/s; p≈4kg·m/s |
| Те же тела, e=1 | ≈−1 и 3m/s; p≈4kg·m/s |
| Normal impulse estimate | ≈4.00012 / 8.00023N·s, допуск .5 |
| Оценка диссипации e=0 / e=1 | ≈8J / 0J |
| Скользящий куб, исходно5m/s | Friction0: ≈5m/s; friction.9: ≈1.77e−9m/s |
| Native joints | fixed/point/distance/spring/hinge/slider устойчивы, моторы работают |
| Breakable fixed | Удаление при превышении реакции; событие содержит силу/момент |
| Ray по box2m, из z5 | Дистанция4m ±.02 |
| Spherecast диаметром.5m | Дистанция3.75m ±.03 |
| Overlap/ignore/masks | Реальные shape query и отбор категорий |
| DOF только X | Y/Z не меняются, mask0 разрешает прохождение без контакта |
| V=1m³, m=500kg, вода1000kg/m³ | Полупогружённое равновесие, Vsub≈.5m³ |
| Центр плавучести half box | (0,−.25,0)m |
| Linear drag b=2kg/s, m=2kg, v0=10m/s, 1s | 60Hz:3.64792, 120Hz:3.66341m/s |
| Аналитический drag | 10/e=3.67879m/s; ошибка уменьшается с шагом |
| Lift ρ1,A2,CL.5,v10 | 50N; точка приложения offsetz=1m |
| Полностью погружённая aero surface | Air lift отсутствует |
| Live материал без SI-прочности | model_inactive, нет деления на ноль/авторазрушения |

## Сталь и бетон: воспроизводимый контроль

Face=.5m² → side=sqrt(.5)=.70710678m → volume=.35355339m³.
Сталь7800kg/m³ → масса2757.716kg. Материал назначен через Materials Lib.
Панель4×3m, локальная Z-толщина .3/.6m; неармированная.
Бетон: density2400kg/m³, E30GPa, tensile3MPa, compressive30MPa,
Gc100J/m², restitution.05; сталь restitution.1. Опоры clamped либо
simply_supported в явно ограниченной panel-модели. Damage2×2, standard.

| v, толщина, опоры, материал | Контакт | Jnormal estimate N·s | σt Pa | max_damage | Отделение ячейки |
|---|---|---:|---:|---:|---|
| 23m/s, .3m, clamped | Да | 69811.8 | 6.98118e6 | 1 | Да |
| 2m/s, .3m, clamped | Да | 6070.17 | 607017 | 0 | Нет |
| 23m/s, .6m, clamped | Да | 69818 | 1.74545e6 | 0 | Нет |
| 23m/s, .3m, simply_supported | Да | 69811.8 | 1.04718e7 | 1 | Да |
| 23m/s, .3m, clamped, strength×4 | Да | 69811.8 | 6.98118e6 | 0 | Нет |

Низкая скорость/толстая панель/более прочный материал изменяют результат
в согласованном направлении. Реальный предел разрушения ими не подтверждён.
События содержат cracked, max_damage, stresses, thickness и energy threshold;
состояние хранит локальные зоны. Полный численный журнал — `numerical.log`.

Для случаев разрушения дополнительно проверено: исходная сущность и её
коллайдер удалены; появились3 static+1 dynamic recipe; ray сквозь выбранную
ячейку после её отделения не попадает в оставшуюся геометрию. Тест не
ограничивается проверкой флага `hole` из события.

## Authority, состояние и расширения

- Сила из Lua проходит очередь серверного шага; NaN/неизвестные параметры
  и мутации чужого тела отвергаются.
- Изменение клиентской таблицы snapshot не меняет World.
- Replica отклоняет старый tick; interpolation учитывает origin rebase.
- JSON roundtrip сохраняет модели, joint recipes, prefab/material/damage
  и оставшийся TTL обломков. source=client и отрицательный tick отвергаются.
- Связанная нативная ServerForce регистрируется под owner provider,
  изменяет скорость по F=ma; serialize/restore продолжает счётчик.
- Unload provider удаляет даже чужие назначения на его модель.
- Spring adapter после restore не создаёт дублирующую связь.
- Старые Materials Lib, GI/Lighting, Terminal/Workspace, avatar/camera,
  Minecraft bridge и world-extension контракты входят в CTest regression.
  Это проверки кода, не подключение к реальному Minecraft-серверу в этой задаче.

## Native полигон

`tools/test_physics_lib_native.py --backend gl` загружает обычную папку мода,
`--backend vk --zip` — обычный ZIP. Изолированные NC_USERDATA, собственные
окна/процессы; личные сохранения не используются.

Полигон сам регистрирует материалы, создаёт prefab через nc.physics,
назначает модели/связи и получает physics:result. Через5 секунд симуляции
он записывает живые измерения через nc.files. Отдельных engine QA hooks
для подсчёта результата этого мода нет. Затем тест повторно открывает
сохранённую сессию и проверяет сохранение моделей/геометрии.

Зафиксированные GL/Vulkan значения близки:

- authority=server, cube_speed=23m/s;
- wall_damage=1, wall_fractured=1, normal impulse≈69812.6N·s;
- joint_broken=1;
- slick_speed≈2.30848m/s, grip_speed=0;
- drag_speed≈3.20670m/s;
- submerged_volume≈.16147m³ для block.7m, wood500kg/m³ в момент5s.

Это динамическое состояние в момент измерения, а не требование точного
статического равновесия всех сцен. CSV содержит траектории масс/скоростей.
GL framebuffer проверен визуально: видна реальная открытая ячейка панели,
деревянный шарнир/пружина и полигон. Vulkan проверен native запуском,
рисованием кадров, telemetry и save/reopen; отдельный Vulkan pixel comparison
не выполнялся. Скриншот GL — `demo-opengl.png`.

После установки отдельно проверен поставленный комплект: OpenGL executable,
общие assets и `mods/physics_lib_demo.zip` взяты из portable-папки. Запуск,
измерения и повторное открытие сессии прошли; `installed-gl.json`.
Обнаружение нового ZIP в основном каталоге модов также прошло core contract.
Прежний surface SDK с Materials Lib проверен native в обоих рендерах;
журналы `regression-sdk-gl.log` и `regression-sdk-vk.log`.

При первой native проверке обнаружен недостающий штатный instanced-box
shader без Fog для визуального водного маркера. Добавлены две стандартные
GL/Vulkan варианты через прежние GI/HDR builders; освещение не переписано.
Маркер не имеет collider и не подменяет плавучесть платформой.

## Повторение

Из корня проекта:

```powershell
cmake --build C:/NoContent-build/gl --config Release --target nc_physics_lib_tests
C:/NoContent-build/gl/Release/nc_physics_lib_tests.exe
ctest --test-dir C:/NoContent-build/gl -C Release --output-on-failure
ctest --test-dir C:/NoContent-build/vk -C Release --output-on-failure
python tools/test_physics_lib_native.py --backend gl
python tools/test_physics_lib_native.py --backend vk --zip
```

Ограничения и формулы находятся в [PHYSICS_MODELS.md](../../PHYSICS_MODELS.md).
Экспериментальный интерфейс не гарантирует four-year ABI; стабильность
нужно фиксировать после завершения обозначенных контрактов/регрессий.
