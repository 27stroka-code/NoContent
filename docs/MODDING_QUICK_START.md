# Первый мод NoContent

1. В папке игры запусти **Create Mod.cmd**. Введи ID, например `my_cube`. Редактируемые файлы появятся в `mods/my_cube`.
2. Запусти **Test Mod.cmd**, введи тот же ID и нажми **G** в комнате. Первое нажатие создаёт куб, следующие подбрасывают его. Игра добавит обязательные зависимости из манифеста.
3. Измени цвет `color` в `mods/my_cube/server/prefabs.json`, закрой тестовую сессию и снова запусти **Test Mod.cmd**. Каждый запуск получает новую комнату и собственные логи в `%LOCALAPPDATA%/NoContent-ModLab`.

Чтобы проверить правку Lua в той же комнате, измени надпись в `client/main.lua` и нажми **Ctrl+F9**. [Что можно перезагрузить](MOD_MANAGER.md#горячая-перезагрузка-lua)

У нового мода уже есть конфигурация автодополнения. Открой папку мода в редакторе с Lua Language Server. [LuaLS для нового и существующего мода](LUALS.md)

Для Vulkan запусти `"Test Mod.cmd" -ModId my_cube -Backend vk`. Для обычной игры включи мод в **Sessions → Create session → Manage mods**. Профиль чистой сборки, включая папку `sessions`, лежит в `%LOCALAPPDATA%/NoContent-Clean`.

## Когда нужен свой объект

- **Модель.** Экспортируй куб из Blender в папку `mods` как отдельный префаб. [Экспорт из Blender](BLENDER_IMPORT.md)
- **Клавиша.** В учебном моде обработчик `action:toss` в `client/main.lua` связывает действие с **G**. [События и команды](MOD_CONTRACT.md)
- **Кнопка.** Для управления из панели Q добавь окно и обработчик кнопки. [Q Workspace по шагам](WORKSPACE_GUIDE.md)

Готовый [учебный куб](examples/modding/lab_block/manifest.json) лежит вне папки активных модов. [Где смотреть ошибки и логи](DIAGNOSTICS.md)
