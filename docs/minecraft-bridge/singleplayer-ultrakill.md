# ULTRAKILL в одиночном winterF — 21 октября 2026

Последующая правка управления: A/D и боковые рывки/скольжение исправлены,
урон от падения отключён на время активного ULTRAKILL. Подробности и проверки:
[movement-fall-fix.md](movement-fall-fix.md).

В `C:/Users/user/AppData/Roaming/.minecraft/versions/winterF/mods` установлены
обновлённые `nocontent-bridge-client-0.1.0.jar` и
`nocontent-bridge-companion-0.1.0.jar`.

Companion теперь разрешает профиль владельцу встроенного сервера автоматически.
Проверка выполняется сервером через `!isDedicatedServer()` и
`isSingleplayerOwner(player.getGameProfile())`. Гостям LAN и игрокам выделенных
серверов автоматический доступ не выдаётся. `enabled=false` и явный
`/ncbridge revoke` имеют приоритет; allow снимает явный запрет. Списки явных
разрешений/отказов очищаются при выходе игрока и остановке сервера.

В игровом профиле создан реальный файл `config/nocontent-bridge-server.toml`:

```toml
enabled = true
singleplayerOwner = true
allowEveryone = false
capabilities = 127
allowUltrakillPvp = false
```

В проверенной версии NeoForge SERVER-конфиг фактически создаётся в каталоге
`config` игрового профиля. Отдельные world/serverconfig и defaultconfigs для этой
установки не потребовались. Остальные конфиги и миры пользователя не изменялись.

При открытии мира NoContent-аддон автоматически согласует возможности. V включает
профиль, повторное V выключает. Команды и включение читов в одиночном мире не нужны.
При отсутствии companion V показывает сообщение вместо молчаливого return.
Также исправлен диагностический экспорт версий Java: берётся фактический ModList,
вместо константы NeoForge 21.1.238.

Проверки:

- Java client/companion собраны; реальный dedicated GameTest прошёл. Он проверяет
  отказ без разрешения, явное разрешение/отзыв, коллизии, cooldown и lease.
- Отдельный настоящий winterF из `C:/NoContent-build/minecraft-profiles/winterF`
  запущен с `-PownerQa`. Новый survival-мир создан с выключенными читами; Java
  проверила `isAllowCommands()==false` и отсутствие уровня оператора 2.
- На OpenGL и Vulkan выполнен `--minecraft-mode-smoke`: V передаётся обычному
  обработчику NoContent, сервер подтверждает активный режим, второе V выключает.
  Команды выдачи разрешения не используются. Маркер:
  `V_toggle_on_off_no_operator_commands=PASS capabilities=127`.
- CTest: 12/12 на каждом Windows-рендере.
- Тестовая Java 19960 закрыта штатно; пользовательская Java 26712 не закрывалась.

Логи: `docs/evidence/minecraft-singleplayer/`. Разработческий мир не является
пользовательским сохранением. Двухклиентный LAN-сценарий отдельно не прогонялся.

Для применения в пользовательском процессе нужен полный перезапуск Minecraft:
новый серверный мод загружается при старте JVM. После запуска winterF открыть
одиночный мир, в NoContent подключиться по F8 и нажать V. В сессии NoContent
должны быть включены `minecraft_bridge`, `ultrakill`, `minecraft_server_compat`;
в последних пользовательских сессиях они уже выбраны.

Исходники: `Companion.java`, `CompanionGameTests.java`, `BridgeClient.java`,
`LocalTransport.java`, `client/build.gradle`, `src/main.cpp` (QA-режим),
Lua-клиенты `ultrakill` и `minecraft_server_compat`, документация.
