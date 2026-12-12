# Линейный HDR и point lights в cd — experimental v0

26.10.2026. Рабочий срез Lighting API перед Shader SDK. По умолчанию остаётся
legacy; обычные карты и сохранения автоматически не переводятся на HDR.

## Включение автором сцены

Владелец профиля с world_lighting + world_geometry может явно включить:

```lua
assert(nc.lighting.set_profile {
    experimental_version = 0, units = "legacy",
    hdr = true, exposure = 0.25,
    ambient = 0, fog = false, sun_intensity = 0
})
local lamp = assert(nc.lighting.create("reference_lamp", {
    experimental_version = 0, kind = "point", units = "cd",
    x = 0, y = 3, z = 0,
    r = 1, g = 1, b = 1,
    intensity = 120, range = 20,
    shadows = true, gi = true, persistent = true
}))
```

Правила явного владения профилем прежние. units="legacy" у профиля означает,
что ambient/fog и базовое солнце остаются художественными параметрами;
единица каждой лампы задаётся независимо. Пример выключает старые солнце/ambient,
чтобы изолировать источник. get_profile().hdr_active показывает фактическую
работу HDR после обновления рендерера. capabilities сообщает hdr=true и
point_cd=true; photometric=false сохраняется: вся цепочка ещё не откалибрована.

В Legacy graphics или без render/filter/blend RGBA16F сохраняется старый путь
с диагностикой. Источники cd приостанавливаются со статусом hdr_required.
Логический cd источник можно зарегистрировать до профиля: порядок загрузки
модов не переопределяет его единицы.

## Цветовой путь

World target — RGBA16F. HDR-ветка 44 стандартных mesh-вариантов пропускает прежние
выходную gamma и восьмибитные dither/clamp. Sky и очистка фона переводят экранный
RGB в линейный цвет. TAA хранит цвет и метаданные в RGBA16F, смешивает линейные
значения без старых gamma-2.2 decode/encode и пересоздаёт историю при смене формата.
Без TAA HDR также работает через собственный world target.

После TAA: ручная экспозиция, поканальный Reinhard и IEC sRGB:

```
x = max(linear_radiance, 0) * exposure
mapped = x / (1 + x)
display = mapped <= 0.0031308
        ? mapped * 12.92
        : 1.055 * mapped^(1/2.4) - 0.055
```

exposure — множитель 1/65536…256, default=1; это не EV100/auto exposure.
Его изменение не требует глобального пересчёта GI или явного сброса TAA.
Выход — sRGB изображение. Отдельные viewmodel/HUD сцены компонуются после
world display transform и сохраняют прежний цветовой путь.

Legacy-постобработка солнечных лучей в HDR временно пропускается: она рассчитана
на экранный цвет. Прямое солнце, тени и World GI работают. В legacy-ветке лучи
и цветокор сохранены.

## Единицы точечных источников

units="cd" — сила света белого point light в канделах; RGB — линейный множитель,
без повторного преобразования через Light.setColor. Семантика соответствует
[KHR_lights_punctual](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_lights_punctual/README.md).
Текущий API: только point, 0…20000 cd, конечный range 0.25…128 м. lm/lx отклоняются.

HDR raster, CPU GI и RT используют одинаковые inverse-square/cutoff:

```
A(d,R) = max(1 - (d/R)^4, 0) / max(d*d, 0.01)
E = intensity_cd * A(d,R) * max(dot(normal, direction_to_light), 0)
```

Минимальный радиус сингулярности r_min=0.1 м задан явно и не зависит от камеры.
За range вклад нулевой. В legacy-ветке растровая формула не переопределяется.
В HDR legacy-цвет логических ламп для transport преобразуется как native direct;
у cd источника оба пути используют исходный linear RGB. Вне HDR прежний legacy
transport input сохранён для совместимости.

## Сохранения и ресурсы

hdr/exposure сохраняются в properties профиля, у cd лампы пишется units="cd".
Отсутствующие поля означают legacy/1 и прежние единицы. Новые поля не добавляются
в legacy profile с defaults без необходимости. Дескрипторы, float targets,
pipeline cache и TAA/GI история не сериализуются. Старые experimental бинарники
могут отклонить новые HDR/cd поля: это не стабильная v1.

Guarded overlays меняют только сборочные копии Doriax: float framebuffer,
совместимые pipelines, presentation и освобождение cache. Исходники C:/Doriax
не меняются. Остальные проходы используют RGBA8. Временные HDR pipelines
освобождаются с исходными ресурсами/миром.

## Проверки

- Обе сборки: 24/24 CTest, включая обычный HDR example-мод, владение,
  suspension вне HDR, roundtrip единиц и сохранение постоянных источников.
- tools/test_hdr.py выполняет настоящий GL4.1 display shader: значения 0…1024,
  три экспозиции, CPU reference с допуском 1.5/255 и сохранение различий выше 1.
  Actual raster attenuation 120 cd проверен против CPU/RT формулы.
- Native GL: из реальной float world/TAA текстуры прочитан peak около 6.3;
  яркость выше 1 сохранилась до display transform, NaN/Inf не обнаружены.
- Native Vulkan/RT: actual RGBA16F world/history, display pass, совпадение
  RGB/intensity direct и GI, повторный запуск и отключение владельца.
  GL без TAA проверен отдельно.
- Генератор 92 mesh/sky/tone SDAT валидирует GL/SPIR-V и при повторе даёт
  побитно те же файлы. Дополнительно обновлены две TAA SDAT версии.

Логи C:/NoContent-build/hdr-*. Использованы изолированные QA сессии.
Пример examples/lighting_hdr_v0 не включается автоматически.

## Границы перед Shader SDK

Это рабочий HDR и экспериментальная cd-семантика point lights. Базовое солнце
не стало lx, emission не объявлен cd/m²; ambient/fog, legacy material factors
и часть texture decoding сохраняют существующие приближения. Исходящий цвет
ограничен 60000 перед half-float storage, legacy GI transport — 10000.
Это инженерные пределы, не физические насыщения поверхности.

Auto exposure, HDR reflection probes, перенос legacy sun shafts, точный IEC input
для всех материалов, spot/directional SI API и полная калибровка ещё требуют работы.
Произвольные авторские шейдеры пока не получают автоматический HDR/PBR fallback:
это задача Shader SDK. Материальный HDR uniform пока внутренний, не стабильный SDK ABI.
