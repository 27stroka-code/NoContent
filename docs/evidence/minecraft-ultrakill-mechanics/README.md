# Проверка ULTRAKILL ↔ Minecraft, 22.10.2026

## Автоматические проверки

- `server-18-gametests.log`: 18/18 настоящих серверных GameTests, включая
  одноблочный проход и падение с края, отскок при рывке, урон мобу, удары по
  материалам, отмену разрушения, дробь, парирование, полёт и взрыв ядра,
  установку настоящего предмета второй рукой с расходованием стека.
- `client-tests.log`: MovementTest, MotionSyncTest и TransportTest. Включены
  три отскока, отклонение четвёртого и восстановление запаса при приземлении.
- `opengl-12-contracts.log`, `vulkan-12-contracts.log`: 12/12 на каждой сборке.

## Запуск двух игр

Использована отдельная копия winterF: 73 мода, Minecraft 1.21.1,
NeoForge 21.1.238, Java 21; отдельные мир и каталог данных NoContent.
Пользовательские сохранения не использовались. Проверка выполнялась в
survival от имени владельца одиночного мира: без читов и операторских прав.

Обе сборки NoContent прошли сценарий подключения, V, мышь, WASD,
Ctrl, F, X, Shift → пробел, V. Поток изображения — 1920×1080.
Серверные ответы о движении намеренно задерживались на 125 мс.

| Сборка | Наибольшая коррекция положения | Резкие коррекции |
| --- | ---: | ---: |
| OpenGL | 0,000132 м | 0 |
| Vulkan | 0,000164 м | 0 |

Это диагностика предсказания и согласования движения, а не измерение
задержки монитора. Полные показатели — в `*-prediction.json`.
В журнале Java подтверждены немедленный поворот мыши, движение до ответа
сервера, рендер реального offhand ItemStack и создание линий скольжения.

`opengl-hold-slide.png` — захват настоящего окна NoContent с Minecraft,
Feedbacker и предметом второй руки. Изображение Vulkan отдельно не
захватывалось; для него проверены работающий поток, сценарий управления
и отсутствие ошибок модов/резких коррекций. Зимняя погода и обучающие
подсказки Minecraft на снимке относятся к тестовой сборке winterF.

Пакеты эффектов для обычного наблюдателя проверяются GameTest без канала
NoContent. Отдельный живой игрок по внешней сети не подключался.
Отмена BlockEvent.BreakEvent проверена тестовым обработчиком; каждый
возможный сторонний мод защиты территорий отдельно не проверялся.

## Установка

Обновлены два JAR в
`C:/Users/user/AppData/Roaming/.minecraft/versions/winterF/mods`:
`nocontent-bridge-client-0.1.0.jar` и
`nocontent-bridge-companion-0.1.0.jar`.
Пользовательский профиль содержит NeoForge 21.1.264; его игровой мир
автоматически не запускался. Установлены совместимые адаптеры для 1.21.1 / 21.1.x.

В `C:/NoContent-Portable/NoContent` обновлены OpenGL/Vulkan executable,
ULTRAKILL-мод, оба установочных JAR и запись контрольных сумм пакета.
Хеши установленных JAR сверены с результатами сборки и копиями в комплекте.

Исходные версии файлов сохранены в
`C:/NoContent-backups/minecraft-ultrakill-mechanics-20261022`.
Установщик также сохраняет предыдущие JAR внутри `winterF/nocontent-backups`.

## Основные исходники изменения

- `integrations/minecraft/common`: PlayerShape и MovementModel.
- `integrations/minecraft/companion`: Companion, BlockInteractions,
  MovementVisuals, mixin SlideEdges, MechanicsGameTests и конфигурация mixin.
- `integrations/minecraft/client`: BridgeClient, MovementPrediction,
  UltrakillClientVisuals, mixin ParticleSprites, MovementTest,
  конфигурация mixin и тестовый флаг Gradle.
- `src/minecraft/BridgeSession.{h,cpp}`, `src/client/ClientBridge.cpp`:
  передача признака offhand в Lua.
- `src/main.cpp`, `tests/minecraft_bridge_tests.cpp`: сценарий проверки
  и проверка нового поля снимка состояния.
- `mods/ultrakill/client/main.lua`, `manifest.json`, `server/prefabs.json`,
  новый `models/leftarm-hold.glb`.
- `tools/build_feedbacker_hold.py`: генерация постоянной позы как анимации.

Исходный `leftarm.glb` и исходники Doriax не изменялись.
