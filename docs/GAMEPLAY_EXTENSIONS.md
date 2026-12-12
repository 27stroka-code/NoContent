# Игровые расширения Lua — 15 октября 2026

Обновление 23 октября: [WORLD_EXTENSION_API.md](WORLD_EXTENSION_API.md) описывает
статические области, окружение, привязку игрока и lifecycle сохранения.

**Обновление 17 октября:** актуальные расширения описаны в [PRESENTATION_API.md](PRESENTATION_API.md). Разделы ниже сохраняют историю API 1.0–1.2. Для текущего мода: Y-скорость ограничена ±80, используется `view_model` со скелетными GLB, модовый HUD, ручной контроллер и лучи от произвольной точки. Противники/волны отсутствуют; старые упоминания их smoke-проверок ниже исторические. Текущий состав проверок описан в новом документе.

Общие API добавлены для настоящего модового режима, без ULTRAKILL-ветвлений в игровом C++. Сам мод — mods/ultrakill. UI/движение работают через GameplayHost, остаются внутри protected trampoline и прежних instruction/command/memory quotas.

## Player state и движение

nc.player.get_state() дополнен grounded, jump, sprint, primary, secondary, cursor, wish и bounds. wish — нормализованное горизонтальное направление WASD в мировых координатах, bounds — половины ширины/глубины и высота комнаты. Состояния клавиш/мыши считываются через Doriax Input. cursor=true при свободном курсоре Q; мод должен учитывать это при стрельбе.

Capability player_movement:

- nc.player.configure_motion(speed, groundSteering, airSteering): скорость 1…15 м/с, steering 0…30 / 0…15. Занимает эксклюзивный слот движения; другой владелец получает player_control_busy. Базовые sprint/crouch speed multipliers временно не применяются, геометрия приседа и масса сохраняются.
- nc.player.set_velocity(x,y,z): требует занятого своим модом слота; конечные значения, x/z ±40, y ±30 м/с. Реальное тело Jolt, без телепортации.
- nc.player.reset_motion(): освобождает только свой слот, возвращая исходные speed/steering. Хост также освобождает его при отключении/ошибке.

Старый player_impulse не меняется. Старые моды без capability сохраняют прежний доступ.

## Overlay и модели

Capability ui_overlay:

- nc.ui.label(id,text,anchor,hold,fade). id до 32 байт, UTF-8 текст до 240 байт без управляющих символов. anchor: bottom_left / bottom_right / top_right / center. hold 0…30 с; 0 — постоянная надпись. fade 0…5 с после hold. Пустой text удаляет свою надпись. Повторный вызов сбрасывает её таймер. До восьми надписей на мод и 128 всего; namespace владельца назначает хост.
- nc.ui.equip_model(prefab): собственный qualified prefab либо пустая строка для удаления. Один владелец модели, до восьми простых частей без текстур; модель следует камере и не создаёт физического тела. Не спавнит игровой объект и не расходует entity ID. Все материалы/размеры исходят из проверенного visual recipe. Чужой namespace запрещён.

Фоновый NoContent не получает прицела и постоянных подсказок. Label создаёт только запросивший её мод. Время label обновляется в игровом update; при pause течение времени приостанавливается. Отключение мода удаляет его UI/модель без необходимости выполнять ненадёжный Lua unload.

## Направленные лучи

nc.world.raycast_direction(dx,dy,dz,distance): world_query или world_physics; конечные компоненты в ±1, длина направления >=0.1, хост нормализует направление. distance 0.1…16 м. Начало всегда в глазах игрока, его тело исключено; произвольную удалённую точку задать нельзя. Ответ как у raycast: hit/entity?/position/distance. Одна команда и настоящий Jolt ray. Дробовик мода отправляет восемь отдельных лучей.

## Lifetime и проверка

GameplayHost.cleanup(owner) вызывается один раз при закрытии живой VM, пока WorldView существует. App::~App вызывает client.shutdown до разрушения view даже на ошибке старта; повторный close закрытой VM хост не вызывает. Native callbacks нельзя сохранять за пределами жизни view.

nc_mod_platform проверяет отказ без capabilities, границы/UTF-8/чужой namespace, передачу таймеров и очистку. --ultrakill-smoke использует настоящие Scene/Jolt и Lua мод: hint hold/fade, V, dash/double jump, три модели оружия, попадания/урон/стиль, волны/снаряд/парирование, повторный вход и полную очистку. --graphics-capture --preview-key V — универсальная QA-автоматизация клавиши и кадра, не специальная ветка геймплея.

## Обновление 1.1: сетки, шкалы, эффекты, стены
player.get_state дополнен feet и wall_normal. Нормаль ближайшей стены получается четырьмя горизонтальными Jolt-лучами по 0.62 м от центра тела с исключением игрока и модовых предметов. Это близость реальной геометрии комнаты, не проверка клавиши или фиксированной позиции камеры.

ui.meter(id,text,anchor,value,r,g,b) — до 180 UTF-8 байт, value и цвет 0…1, якоря bottom_left / bottom_right / top_right; те же восемь слотов владельца. Хост создаёт панель, фон шкалы, заполнение и текст; пустая ui.label с тем же ID удаляет весь набор.

ui.effect(kind,x,y,z,r,g,b) — ui_overlay, kind flash / sparks / clear. Конечная позиция в пределах обычных ±1000, цвет 0…1. Flash — реальный point light до 75 мс, до четырёх владельцев одновременно; sparks — короткоживущие визуальные частицы без тел, до 96 на владельца и 256 всего. clear удаляет только эффекты владельца. Cleanup при выключении/ошибке также удаляет их.

recipe.view_mesh — безопасный путь models/... к JSON-массиву треугольников. Вершина: [x,y,z,r,g,b], конечные координаты ±2 м, цвета 0…1, до 24000 вершин и 3 МиБ на файл. Текстуры/произвольные native импортеры не нужны; чтение идёт через ModFileSystem и работает в ZIP. В UI equip_model сетка заменяет примитивы без создания тела. Авторские сетки создаёт tools/build_ultrakill_models.py; для игры Python не нужен. Цвета авторского ассета переведены в линейное пространство перед записью.

manifest.retired_settings: до восьми валидных ключей прежних параметров. Только явно перечисленные удалённые overrides игнорируются; прочие неизвестные ключи по-прежнему ошибка. Это позволяет загрузить старые сессии без возвращения ненужных полей в UI.

## Instrument panels (1.2)
`nc.ui.meter(id,text,anchor,value,r,g,b[,style])` keeps the seven-argument form. Optional style is bounded to `sidearm`, `scatter`, `coil`, `segments`, or `rank`; unknown/non-string styles return `invalid_meter_style` before reaching the renderer. Styles are presentation only; charge, stamina and score remain mod-owned Lua state. `segments` draws three independently filled cells; other instrument styles use built-in asset://ui plates. Changing style recreates just that widget. Empty ui.label with the same id removes it; owner cleanup removes every image, segment and text.
Viewmodel motion is predominantly vertical, grounded walking bob, with much smaller lateral sway; speed gates the movement. V1 arm import sources and extraction are documented in art/v1-reference/README.md.
