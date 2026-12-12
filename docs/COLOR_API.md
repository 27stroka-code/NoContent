# Color API — experimental v0

Независимая C++17-библиотека и публичный Lua-модуль `nc.color`. Не управляет сценой,
световыми объектами или временем. Работает одинаково для OpenGL и Vulkan.

## Значения, диапазоны, ошибки

Lua-цвет — таблица с **явным** пространством:

```lua
{space="linear", x=1.5, y=0.2, z=0.1, alpha=1, premultiplied=false}
```

`x/y/z` — компоненты соответствующего пространства, не обязательно RGB.
Значения копируются; градиенты не хранят ссылок на изменяемые входные цвета.
Числовые строки, NaN, infinity, неизвестные поля цвета и неизвестные пространства
не принимаются. Ошибка публичной операции возвращает `nil, error`.
Конструкторы/преобразования C++ бросают `std::invalid_argument`.

| Пространство | x | y | z |
|---|---|---|---|
| srgb | R | G | B |
| linear | R | G | B |
| hsv | H, градусы | S [0,1] | V [0,1] |
| hsl | H, градусы | S [0,1] | L [0,1] |
| oklab | L (SDR обычно [0,1]) | a | b |
| oklch | L | C ≥0 | H, градусы |

Углы циклические; конструкторы Lua нормализуют их в [0,360).
Alpha всегда линейная, [0,1], не подвергается gamma-коррекции.
По умолчанию используется straight alpha. sRGB/linear и OKLab поддерживают
расширенный диапазон, включая значения >1 и отрицательные вне охвата.
Защитный предел абсолютной компоненты — 1e6; выход вычисления за него означает
ошибку, а не скрытое обрезание. HSV/HSL определены для SDR: преобразование HDR
или заметно выходящего за sRGB охват цвета отвергается. На SDR-границе допускается
только округление численной погрешности до 1e-6.

## Конструкторы и преобразования Lua

```lua
local C = nc.color
local warm = assert(C.hex("#FFAA66"))
local transparent = assert(C.hex("#FA68")) -- #RGB, #RGBA, #RRGGBB, #RRGGBBAA
local a = assert(C.rgb(255, 120, 50))       -- 3 компоненты 0..255, alpha=1
local b = assert(C.rgba(255,120,50,128))    -- включая alpha 0..255
local c = assert(C.srgb(1,.5,.2,.5))       -- нормализованные/extended RGB, alpha 0..1
local light = assert(C.linear(4,2,1))      -- HDR linear, alpha по умолчанию 1
local hue = assert(C.hsv(30,.8,1))
local pastel = assert(C.hsl(30,.8,.5))
local lab = assert(C.oklab(.7,.1,.03))
local lch = assert(C.oklch(.7,.15,30))
```

Доступны `to_srgb`, `to_linear`, `to_hsv`, `to_hsl`, `to_oklab`, `to_oklch`.
Alpha сохраняется. sRGB transfer — кусочная IEC-функция с порогами .04045 и .0031308,
с signed-extension для отрицательных RGB. OKLab — матрицы Björn Ottosson 2021,
белая точка D65, настоящий cube root. OKLCH — полярная форма OKLab.

Внеохватные RGB сохраняются при преобразовании. Для ограниченного потребителя
выберите явную политику, например:

```lua
local display = assert(C.clamp(assert(C.to_srgb(lch))))
local r,g,b,a = C.channels(display,"srgb")
nc.ui.widget("label","Colour sample",1,r,g,b,a)
```

`clamp` принимает только RGB, обрезает компоненты в [0,1]. Это простое gamut clipping,
не перцептуальное gamut mapping и не tone mapping. `channels` возвращает 4 числа
в явно выбранном пространстве (по умолчанию linear), удобно для старых UI API.
Нормализованные RGB не интерпретируются как байты автоматически.

## Интерполяция и прозрачность

```lua
local halfway = assert(C.lerp(a,b,.5)) -- linear RGB, straight alpha
local perceptual = assert(C.mix(a,b,.5,"oklab"))
local rotated = assert(C.mix(C.hsv(350,1,1),C.hsv(10,1,1),.5,"hsv","shortest"))
local faded = assert(C.mix(C.hex("#F000"),C.hex("#00FF"),.5,"linear","shortest","premultiplied"))
```

`mix` поддерживает linear, srgb, hsv, hsl, oklab, oklch; t должен быть [0,1].
Hue paths: `shortest` (по умолчанию), `increasing`, `decreasing`, `longest`.
Для shortest ровно 180° выбирается increasing. У ахроматического цвета оттенок
наследуется от хроматического конца, чтобы серый не навязывал красный hue.

Alpha интерполируется линейно. При `premultiplied` интерполяции компоненты,
кроме угла hue, взвешиваются alpha, затем результат возвращается как straight.
Это полезно для плавного исчезновения без вклада скрытого RGB прозрачного конца.
`premultiply(color)` возвращает явно помеченный linear RGB; `unpremultiply`
обращает операцию, при alpha=0 задаёт RGB=0. Остальные преобразования требуют
сначала явно выполнить unpremultiply — случайное повторное умножение исключено.

## Градиенты и анимации

```lua
local gradient = assert(C.gradient{
    space="oklab", hue="shortest", alpha="straight",
    stops={{1,"#372B80"},{0,"#FF7A3D"},{.5,"#E84C88"}}
})
local color = assert(gradient:sample(.35))

local pulse = assert(C.animation{
    colors={"#FF2200","#FFAA00"},duration=2,
    loop=true,ping_pong=true,interpolation="oklab"
})
local animated = assert(pulse:sample(elapsed_seconds))
```

1–1024 stops; позиции [0,1] сортируются устойчиво. Совпадающие позиции образуют
ступень: в самой точке выбирается последний stop. Вне диапазона берётся крайний
цвет; один stop образует постоянный градиент. Сэмплирование — бинарный поиск.

Анимация распределяет цвета равномерно; duration — время одного прохода в секундах,
0 < duration ≤1e9. Loop повторяется, ping_pong делает обратный проход. Без loop
конечное состояние удерживается; без ping_pong это последний цвет, с ним — первый
после обратного прохода. Отрицательный elapsed отвергается. Собственного таймера нет.

Градиенты/анимации — ограниченные Lua-объекты с закрытыми копиями stops. Их память
входит в существующий лимит VM и освобождается сборщиком/выгрузкой мода. Объекты
не создают серверных handles, потоков или callback-циклов. Частота вычисления не
ограничена; применение результата к сцене может иметь бюджеты соответствующей API.

## Температура

`C.temperature(kelvin)` принимает 1000–15000 K, возвращает linear RGB.
Используется аппроксимация Krystek 1985 для планковского локуса в CIE 1960 uv,
затем xyY → XYZ → linear sRGB. Отрицательные RGB этой модели обрезаются, результат
нормализуется по максимальному каналу. Это явно выбранное приближение цвета
чёрного тела, без спектрального интегрирования и без расчёта мощности.
6500 K близок к белому, но чёрное тело 6500 K не тождественно D65.

## Materials Lib и освещение

Старые массивы `{r,g,b}` материалов **остаются linear RGB**. Tagged-цвет автоматически
преобразуется один раз в linear:

```lua
nc.materials.register{
    id="example:paint",physics={density=650},
    visual={base_color=C.hex("#CC885580"),alpha_mode="blend",
            emissive_color=C.linear(4,1,.2),roughness=.7}
}
nc.entity.set_material_overrides(entity,{
    visual={base_color=gradient:sample(t)}
})
nc.lighting.set_color(lamp,C.temperature(3200))
```

Base color ограничен [0,1], emission — [0,10000]. Внеохватный tagged-цвет
отвергается потребителем; Color API сам его не обрезает. Alpha base_color
задаёт opacity, если opacity не передана явно. Явная opacity имеет приоритет.
Emissive alpha не используется как покрытие. Для прозрачности нужно выбрать
существующий alpha_mode blend/mask: opaque по контракту игнорирует opacity.
Это относится и к экземплярам. Визуальное переопределение сохраняет физические
свойства и не вызывает обновление массы/инерции физического адаптера.

`lighting.set_color` сохраняет остальные свойства лампы и её владение/handle:
intensity, units, range, flags, attachment. Цвет должен быть opaque, RGB неотрицательный,
до 10000. Tagged sRGB/HSV/OKLab и температура преобразуются в linear; отмечается
color_space=linear, чтобы старый renderer не декодировал результат повторно.
Метка сохраняется в сессии. Old legacy r/g/b остаются sRGB-подобными, cd — linear;
новая необязательная color_space допускает явное описание legacy-лампы.

Изменение цвета не меняет числовой intensity. Яркость и интегральный световой поток
при этом не обязаны сохраняться: Color API не заменяет фотометрическую модель.
HDR нужен для сохранения ярких результатов до существующего tone mapping;
поддержка HDR-монитора не добавляется.

`nc.ui.particles({color=tagged_color,...})` также принимает цвет: переводит его в
sRGB для существующего интерфейса частиц, переносит alpha в opacity, если последняя
не задана явно. Renderer декодирует RGB один раз. Старые тройки не меняют смысл.

## Surface SDK, текстуры и рендер

Общий CPU transfer находится в src/color; общий GLSL — assets/shaders/color/transfer.glsl.
В shipped PBR fragment programs для GL и SPIR-V заменены только цветовые transfer
функции и декодирование emissive images. Vertex programs, reflection, depth и
существующий Reinhard/exposure output не менялись.

- Base/emissive изображения хранятся как обычные UNORM-байты, декодируются один раз
  в шейдере; alpha остаётся линейной.
- Normal, metallic/roughness и occlusion — data textures; декодирование не применяется.
- CPU-захват текстур для GI использует тот же IEC transfer с отдельным color/data ключом.
- HDR material/light значения сохраняются float; прежний защитный потолок shader
  output 60000 перед RGBA16F остаётся. Выход на экран использует прежний tone mapping.
- Surface SDK hook получает **linear** цвет. Не декодируйте вход ещё раз.
  Fallback PBR-материал остаётся общим представлением для GI.

Сборка: существующие shader builders → build_hdr.py → build_color_pipeline.py.
Цветовой overlay сохраняет HDR build-state. Для пользовательского скомпилированного
Surface-пакета новый fingerprint baseline потребует пересборки shader_sdk.py;
до этого работает существующий безопасный PBR fallback. ABI resources не расширена.
Исходники Doriax и сторонние shaderpacks не меняются.

## C++ API

```cpp
#include "color/Color.h"
using namespace nc::color;
ColorSRGB encoded{.5,.25,.1,1};
ColorLinear radiance = toLinear(encoded); // отдельные типы, без implicit conversion
Color value = convert(hex("#FFAA66"),Space::oklab);
Gradient gradient({{0,hex("#FF2200")},{1,hex("#FFAA00")}},Space::oklab);
Animation animation(gradient,2,true,true);
auto sampled = animation.sample(seconds);
```

Типы ColorRGBA<Space>, ColorSRGB, ColorLinear, ColorHSV, ColorHSL, ColorOKLab,
ColorOKLCH, ColorTemperature. В универсальном Color пространство — явный enum.
Все вычисления double, передача существующим renderer-контрактам — float.

## Демо, проверки и дальнейшее развитие

Мод **Color API — Chromatic Studio**, карта color_api_demo.studio: HSV-круг,
три ряда градиентов, пять температур, анимированные материал и отдельная лампа,
HDR emission 1×/4×/16×. C переключает обзор/свободную камеру. Используется публичный
Lua API. Отдельный запуск — «Запустить Color Studio.cmd».

Проверки и точные ограничения графической верификации:
[evidence/color-api/VALIDATION.md](evidence/color-api/VALIDATION.md).

Для v1: перцептуальное gamut mapping, палитры/контраст и accessibility,
расширенные рабочие gamut (Display P3/Rec.2020), формальный контракт текстурных
профилей и измеряемое межбэкендное соответствие изображения. v0 не реализует
ICC, спектральный рендер, CSS parser целиком, tone mapping или HDR display output.

Математические источники: [W3C CSS Color 4](https://www.w3.org/TR/css-color-4/),
[OKLab — Björn Ottosson](https://bottosson.github.io/posts/oklab/),
[Filament: цветовая температура и Krystek](https://google.github.io/filament/Filament.html).
