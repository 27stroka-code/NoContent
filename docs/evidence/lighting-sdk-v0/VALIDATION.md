# Lighting Tools / Surface SDK v0 — проверка 27.10.2026

Срез включает `nc.lighting.patch`, независимый `lighting_tools`, обязательный
PBR-материал и optional surface-colour shader package. Doriax engine не изменён.
Интерфейс experimental v0; это не полный произвольный lighting/BRDF SDK.

## Контрактные проверки

- OpenGL Release: CTest 27/27, `gl-ctest.log`.
- Vulkan Release: 26/27 при параллельной нагрузке, затем оставшийся
  `nc_core_contract` успешно повторён отдельно. Логи `vk-ctest.log` и
  `vk-rerun.log`. Первая ошибка относится к существующей проверке Lua с коротким
  бюджетом времени; её нельзя скрывать как чистый первый проход 27/27.
- `nc_lighting_tools`: настоящие события общего Workspace, создание/редактирование,
  Apply, undo, placement, clone, подтверждение удаления; атомарный patch,
  владелец/устаревшие handles/строгие типы; экспорт 256 источников в настоящий
  файл в пределах Lua-квоты; закрытие и восстановление источников новой сессией.
- `nc_material_resources`: строгий PBR-контракт, пути, версии, fingerprints,
  обязательный fallback при ошибке optional shader package.
- `test_shader_sdk.py --sdk C:/VulkanSDK/1.4.357.0/Bin`: 36 настоящих GL/SPIR-V
  вариантов, неизменный vertex stage, детерминированная повторная сборка,
  ошибка GLSL сохраняет предыдущий package, проверки traversal.
  Повторено после изменения атомарной публикации SDK.

## Настоящий renderer

Все запуски изолированы в `C:/NoContent-build/lighting-sdk-native/`:
собственные portable marker, mods, userdata и сессия `lightingqa`.
Пользовательские сохранения не открывались.

| Сценарий | Результат |
| --- | --- |
| OpenGL custom shader | GPU shader создан; факторы материала и GI capture совпадают |
| OpenGL намеренная ошибка драйверной компиляции | Работает PBR fallback, карта продолжает работать |
| OpenGL несовместимый fingerprint | Работает fallback с диагностикой |
| OpenGL неверный optional package | Работает fallback, мод не выгружается |
| OpenGL legacy policy | Работает базовый материал |
| OpenGL ZIP-мод | Shader читается через ModFileSystem без внешней распаковки |
| OpenGL закрытие/повторный запуск | Лампы сохраняются; демонстрационный объект не дублируется |
| Vulkan custom SPIR-V + RTX 3060 GI | GPU shader создан; transport `gpu-rt`, без CPU fallback |
| Vulkan принудительный fallback + RT | Карта и PBR/GI материал остаются рабочими |

Во всех запусках настоящий Lua-мод открывался через общий dock и обрабатывал
ввод числа в поле и кнопку Apply. `lighting-tools-restored.png` — настоящий
OpenGL framebuffer после восстановления. По нему проверены размеры и видимость
элементов, включая нижнюю строку состояния. Vulkan запускался скрытым:
проверены реальные GPU resources/scene/RT, но desktop screenshot для него не
получен и визуальная проверка такого снимка не заявляется.

Штатные vertex/depth/resource interfaces не расширяются hook. Проверка smoke
не является полным визуальным сравнением всех теней или всех GLB форматов.

В некоторых ранних native логах состояние package называется `active`.
В окончательном бинарнике оно уточнено как `validated`: создание GPU resource
отложено ShaderPool, а не подтверждается одним разбором package.

## Воспроизведение

Из исходного проекта:

```text
ctest --test-dir C:/NoContent-build/gl -C Release --output-on-failure
ctest --test-dir C:/NoContent-build/vk -C Release --output-on-failure
python tools/test_shader_sdk.py --sdk C:/VulkanSDK/1.4.357.0/Bin
python tools/test_lighting_sdk_native.py --backend gl --case active
python tools/test_lighting_sdk_native.py --backend vk --case active
```

Для ZIP native case нужен свежий изолированный каталог, поскольку сохранённая
копия source намеренно находится вне обнаруживаемого mods-каталога.
Параметры/скрипты QA не запускаются при обычном входе в игру.
