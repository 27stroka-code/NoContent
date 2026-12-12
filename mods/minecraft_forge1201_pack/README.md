# Minecraft Bridge · Forge 1.20.1 Archive

Отдельный аддон для сборки Forge 1.20.1. Основной профиль пользователя — `absolute ultracraft`.
Версии: Minecraft **1.20.1**, Forge **47.4.28**, Java **17**.

В лаунчере запустите профиль `absolute ultracraft`. В сессии NoContent
включите `minecraft_bridge` и нажмите **F8**. Для способностей NoContent включите
также `ultrakill` и `minecraft_server_compat`. **F7** показывает фактическую версию
подключённого клиента и состояние серверного адаптера.

Моды выполняются настоящим Java-клиентом Minecraft. Их окна, предметы, сущности,
генерация и серверная логика остаются у исходных модов. Серверу по-прежнему нужны
его обычные игровые моды и совместимый загрузчик.

В папке `mods` Minecraft находятся отдельные компоненты:

- `nocontent-bridge-forge1201-client-0.1.0.jar` — изображение и ввод.
- `nocontent-bridge-forge1201-companion-0.1.0.jar` — разрешённые сервером способности.
- `nocontent-bridge-forge1201-packcompat-0.1.0.jar` — совместимость этой сборки:
  владелец движения Ultracraft и диагностика загруженных модов.

Активные крылья Ultracraft имеют приоритет над контроллером движения NoContent.
Отключите собственный режим Ultracraft перед включением режима NoContent на V.
Обычные предметы и механики Ultracraft при этом остаются доступны.

Из двух Cave Dweller выбрана **1.6.4**. Исходный ZIP сохранён.
Состав и контрольные суммы находятся в `config/nocontent-pack-manifest.json`,
фактически загруженные ID — в `config/nocontent-pack-status.json`.
