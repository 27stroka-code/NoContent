# Minecraft Server Compatibility

Отдельный мод-аддон NoContent. Зависимости: `minecraft_bridge`, `ultrakill`.

В одиночном Minecraft после установки companion доступ автоматически получает
владелец встроенного сервера: V включает и выключает ULTRAKILL без команд и читов.
Флаг `singleplayerOwner` в `config/nocontent-bridge-server.toml` по умолчанию true.
На выделенных серверах и для гостей LAN сохраняется явное разрешение администратора.

Согласует optional capabilities. F9 — повторное согласование; V — запрос ULTRAKILL. Без server companion или разрешения администратора не включает расширенные способности.

`nocontent-bridge-companion-0.1.0.jar` устанавливается в **mods Minecraft-сервера**. Он не заменяет Create/TACZ/MTS/Cold Sweat и не делает серверные Java-моды исполнимыми в Lua. Клиентам друзей не требуется NoContent для обычной игры; совместное соединение ещё должно быть подтверждено на настоящем dedicated server.

См. `docs/minecraft-bridge/capability-contract.md` и результаты проверок.
