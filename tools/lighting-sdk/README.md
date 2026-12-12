# Lighting Tools и Surface Shader SDK — experimental v0

1. Включите мод **Lighting Tools** в параметрах своей игровой сессии.
2. В игре откройте **Q → Lighting Tools**. При включении лампы не создаются.
3. Нажмите «+ Лампа», измените значения и нажмите «Применить».
4. Лампы с включённым «Сохранять» входят в снимок сессии.
5. «Экспорт Lua» сохраняет `<каталог сессии>/lighting_tools/lighting.lua`.

Инструмент редактирует собственные источники. Профиль карты и лампы других
модов не меняют владельца. Для candela нужен HDR-профиль карты.

Подробности: [Surface Shader SDK v0](../../docs/SHADER_SDK_V0.md),
[Lua Lighting API](../../docs/LIGHTING_API_V0.md),
[HDR](../../docs/HDR_LIGHTING_V0.md).

Готовый пример находится рядом в `examples/surface_sdk_v0` внутри portable.
Скопируйте его папку целиком в `mods` и включите **в новой тестовой сессии**.
Для запуска готового примера компиляторы и Python не нужны.

Пересборка из корня portable-папки после изменения `shaders/tint.glsl`:

```text
python tools/shader_sdk.py --mod tools/lighting-sdk/examples/surface_sdk_v0 --source shaders/tint.glsl --sdk <VulkanSDK/Bin>
```

Нужны Python 3, glslangValidator, spirv-cross и spirv-val. Сборщик также читает
штатные `assets/shaders` данной версии игры. Он не запускается из игрового Lua.
Первый SDK меняет цвет освещённой поверхности; не заменяет произвольно BRDF,
геометрию, depth или транспорт GI. Для них сохраняется объявленный PBR fallback.
