# Кора Skybox 1.1.2

Финальная текстура: [bark-painted.png](C:/NoContent/mods/skybox/textures/bark-painted.png).
Копия для материала: `mods/skybox/textures/bark.png`; PNG встроен также в
`mods/skybox/models/tree.glb`. Размер 1254×1254 RGB. Источник хранится в проекте,
повторный запуск генератора больше не возвращает прежние синусоидальные полосы.

Использован встроенный image_gen (генерация и последующее упрощение рисунка),
CLI/API с ключом не применялись. Первый подробный вариант пользователь отклонил;
он не включён в устанавливаемый мод. Финальный вариант — матовая рисованная
кора с приглушёнными коричневыми оттенками и мягкими бороздами.

## Финальный запрос к генератору

Transform this bark texture into a deliberately simple stylized game texture that
matches soft painted grass and a low-detail game world. IMPORTANT: remove all
photographic realism, tiny cracks, pores, flakes, sharp microtexture, complex fine
grain and deep shadows. Use a very restrained palette of four or five matte muted
warm brown and grey-brown tones. Broad softly painted irregular patches, just a
few short thin angular broken grooves suggesting bark; grooves are subtle dark
brown, not black and not regularly spaced. The surface should mostly be calm,
flat and clean, with very low contrast and simple shapes. Imagine a hand-painted
adventure game material, not a photograph or realistic scan. No outlining every
plate, no relief shading, no dramatic highlights, no gritty surface. Avoid evenly
spaced vertical stripes or a corrugated appearance. Seamless square tile with flat
diffuse lighting, no border, no text, no tree silhouette, texture only.

## Наложение и проверка

UV ветвей/ствола теперь использует настоящую длину изогнутой ветви: V = длина / 1.1 м.
Число повторений U связано с окружностью основания и округлено до целого, чтобы
согласовать шов. Рисунок не зависит от числа сегментов ветви. Геометрические
позиции, нормали, цвета вершин дерева и вся модель острова побитово сохранены;
меняются только UV и рисунок коры. Размеры карты, дерево 19 м, трава и коллизии
не меняются. Ядро и EXE не изменялись.

Штатная проверка GLB/Lua прошла; native GL/Vulkan с TAA: кору проверили вблизи,
ошибок модов/рендера нет, настоящие Jolt-проверки и сохранение сессии проходят.
Кадры и логи: `C:/NoContent-build/gi-rt-native-qa/skybox-bark-painted-*`.
Резервная копия: `C:/NoContent-backups/skybox-bark-20261024`.
