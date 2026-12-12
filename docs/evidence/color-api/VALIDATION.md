# Color API v0 — отчёт проверки, 2026-10-29

Статус: экспериментальный v0 реализован. Это API цвета, а не новая модель освещения.

## Выполненные проверки

| Проверка | Результат |
|---|---|
| Release OpenGL, CTest | 34/34 PASS, 46.98 s |
| Release Vulkan, CTest | 34/34 PASS, 47.11 s |
| Color CPU/Lua | IEC контрольные значения, OKLab red, 750 round-trip преобразований, alpha/HDR, hue/ахроматика, градиенты, анимации, ошибки |
| Совместимость | Материалы и их overrides; физический адаптер не вызывается при смене цвета; LightingJson сохраняет linear/HDR; Lua isolation и unload |
| Реальная сессия GL и VK | 49 тел, анимированные материал/лампа, density=1200, intensity=100 cd, HDR emission=16 |
| Повторное открытие GL и VK | PASS; сохранённые образцы удаляются пакетами, лимит команд не превышен |
| Старый legacy-свет в GL/VK | #808080 → linear 0.2158605; intensity=1, units=legacy сохранены, double decode отсутствует |
| OpenGL GPU readback | IEC decode/encode, float HDR, alpha=.37 и data channels, численные допуски |
| Шейдеры обоих бэкендов | 218 fragment programs: GLSL compile, SPIR-V compile/validation; reflection и vertex stages сохранены |
| HDR regression | Floating highlights 0..1024, 3 exposure, HDR reflection GL/VK, GPU inverse-square PASS |

Подробные логи лежат рядом в logs/. shader-receipt.json перечисляет обновлённые
программы и SHA256. Для пересборки shaders: штатные builders → build_hdr.py →
build_color_pipeline.py. Собственные скомпилированные Surface SDK пакеты нужно
пересобрать под новый baseline; до этого используется штатный PBR fallback.

## Визуальные свидетельства

![Реальная студия OpenGL](gallery-gl.png)

Проверено изображение **собственной скрытой тестовой сессии OpenGL**, полученное
из framebuffer игры. Скриншот не является макетом. Видны HSV-круг, три ряда
градиентов, Kelvin-сферы, HDR-панели и два анимированных образца.
Запись видео и захват рабочего стола не выполнялись.

Vulkan реально запускает ту же карту и выполняет проверки scene/material/light,
но визуальное pixel-to-pixel совпадение GL/VK **не подтверждено**: парный снимок
Vulkan и автоматическое сравнение изображений здесь не получены.
Результаты GPU readback относятся к OpenGL, не к Vulkan.

## Ограничения и v1

- Kelvin — нормализованная аппроксимация Krystek, 1000–15000 K; не спектральная модель.
- HSV/HSL — SDR; отрицательные/расширенные RGB сохраняются в остальных моделях.
- Материалы ограничивают base color и emission своим контрактом, отдельно от Color API.
- Alpha требует подходящего alpha_mode; opaque остаётся opaque.
- Градиенты: максимум 1024 stops; анимации задаются временем вызывающего кода.
- Нет ICC, широкого gamut, полного CSS parser, автоматического gamut mapping,
  отдельного tone mapper или поддержки HDR-монитора.
- Смена цвета сохраняет числовую intensity лампы, но не гарантирует постоянный
  световой поток/воспринимаемую яркость.
- В v1: perceptual gamut mapping, palettes/accessibility, Display P3/Rec.2020,
  texture profile contract и измеряемое межбэкендное визуальное соответствие.

Полный контракт и все Lua/C++ функции: [COLOR_API.md](../../COLOR_API.md).
Аудит и перечень файлов: [CHANGES.md](CHANGES.md).
