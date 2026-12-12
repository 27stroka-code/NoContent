# Configure, build, run и smoke

Основная конфигурация — Windows x64, Visual Studio 2022, Release и Doriax 0.8.5. Исходники движка взяты из тега `v0.8.5` с подмодулями.

## Быстрые команды из C:\NoContent

```powershell
.\build_gl.bat
.\run_gl.bat
.\build_vk.bat
.\run_vk.bat
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\dev.ps1 -Action test -Backend gl
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\dev.ps1 -Action test -Backend vk
```

Build вызывает configure и затем build; всегда копирует Lua/mods/assets. Run запускает уже собранную версию. После изменения Lua/JSON повтори build и перезапусти игру. Исходники меняй в C:\NoContent, а не рядом с exe: runtime copies будут перезаписаны.

## Прямой CMake workflow

Developer PowerShell for VS 2022. Если cmake не в PATH, временно добавь его для этой консоли:

```powershell
$env:PATH = 'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;' + $env:PATH
```

OpenGL:

```powershell
cmake -S C:/NoContent-deps/doriax-0.8.5/engine -B C:/NoContent-build/doriax085/gl -G "Visual Studio 17 2022" -A x64 -DAPP_NAME=NoContent -DPROJECT_ROOT=C:/NoContent -DGRAPHIC_BACKEND=glcore -DCPP_EXCEPTIONS_ENABLED=ON
cmake --build C:/NoContent-build/doriax085/gl --config Release --parallel 4
& C:/NoContent-build/doriax085/gl/Release/NoContent.exe
```

Vulkan:

```powershell
$env:VULKAN_SDK = 'C:\VulkanSDK\1.4.357.0'
cmake -S C:/NoContent-deps/doriax-0.8.5/engine -B C:/NoContent-build/doriax085/vk -G "Visual Studio 17 2022" -A x64 -DAPP_NAME=NoContent -DPROJECT_ROOT=C:/NoContent -DGRAPHIC_BACKEND=vulkan -DCPP_EXCEPTIONS_ENABLED=ON
cmake --build C:/NoContent-build/doriax085/vk --config Release --parallel 4
& C:/NoContent-build/doriax085/vk/Release/NoContent.exe
```

SDK 1.4.357.0 размещён в указанной папке через официальный режим `copy_only=1`. Глобальные PATH, VULKAN_SDK и регистрация layers этим способом не настраиваются. dev.ps1 задаёт VULKAN_SDK только своему процессу, если переменная ещё не определена. Драйвер не менялся. [Документация LunarG об установке](https://vulkan.lunarg.com/doc/view/1.4.357.0/windows/getting_started.html).

Игра читает ресурсы относительно exe и сама устанавливает эту рабочую папку. Backend печатается первой строкой nocontent.log. Нет второго renderer: обе сборки используют один WorldView поверх Doriax.

## Тесты без окна и без Doriax runtime

```powershell
cmake -S C:/NoContent -B C:/NoContent-build/doriax085/core -G "Visual Studio 17 2022" -A x64
cmake --build C:/NoContent-build/doriax085/core --config Release --parallel 4
ctest --test-dir C:/NoContent-build/doriax085/core -C Release --output-on-failure
```

Из движка используются только исходники библиотеки Lua и json.hpp. Это проверяет, что игровое ядро действительно независимо от Scene/renderer. Та же цель nc_tests доступна и в gl/vk solution.

В headless-сборке нет подключённого PhysicsBackend. Она проверяет данные и контракты; физические команды явно возвращают physics_unavailable. Реальное движение проверяется оконным расширенным smoke с Doriax/Jolt.

Отдельные графические smoke:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/smoke.ps1 -Backend gl
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/smoke.ps1 -Backend vk
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/smoke.ps1 -Backend gl -Physics
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/smoke.ps1 -Backend vk -Physics
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/smoke.ps1 -Backend gl -Events
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/smoke.ps1 -Backend vk -Events
```

Smoke запускает exe с `--smoke`, ждёт не более 30 секунд. Он проверяет уменьшение капсульного хитбокса и массы при приседе, прыжок, возвращение на пол и готовность рендера без появления табуретки. После штатного освобождения App пишет smoke.ok. Скрипт проверяет marker, exit code и error log. Это проверка рабочего пути и ресурсов, не сравнение пикселей и не GPU benchmark.

Флаг -Physics запускает --physics-smoke: реальные Jolt-контакты со стенами/телами/игроком, массу/плотность/фиксированный шаг, cylinder/compound, static/kinematic, трение/сон/пробуждение/телепорт и освобождение. Затем запускается игровой smoke, создающий шар демомода и тестовые повёрнутые compound/cylinder; проверяется совпадение отображения с backend и готовность GPU. Тестовые prefab добавляются только для Physics/Events smoke. tools/dev.ps1 -Action test запускает ctest и три smoke последовательно.

Флаг -Events запускает --events-smoke: реальная агрегация контактов compound с полом, wall begin/end, удаление соприкасающегося тела, луч взаимодействия камеры в пределах 3 м. Затем обычные обработчики G создают шар и добавляют импульс; Lua меняет цвет при реальном контакте стены. Проверяется unload, отсутствие оставшихся подписок/actions, физических тел и визуальных объектов демомода. Безоконный nc_event_contract отдельно проверяет права, lifecycle, payload, очереди, рекурсию, квоты и нехватку памяти при доставке.

Отдельная проверка ошибок startup (закрой игру перед запуском):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/startup_errors.ps1 -Backend gl
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/startup_errors.ps1 -Backend vk
```

Этот тест временно переименовывает только runtime-копию shader или manifest в Debug-папке, затем восстанавливает файл в finally. Отсутствующий shader остаётся критической ошибкой без smoke.ok; отсутствующий manifest отключает chair, но оставляет игру и независимый physics исправными с smoke.ok. Исходники модов не меняются.

Проверки отказоустойчивости Этапа II в запущенной игре:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/mod_failures.ps1 -Backend gl
powershell -NoProfile -ExecutionPolicy Bypass -File C:/NoContent/tests/mod_failures.ps1 -Backend vk
```

Тест создаёт только временные ii_bad/ii_dependent/ii_good в runtime/mods, отказывается перезаписывать существующие папки и удаляет свои проверенные пути в finally. Девять сценариев: syntax, start, runtime, action, instruction, memory, world bounds, finalizer, texture. Проверяет независимые callbacks, отключение потребителя, JSONL и реальные World/Jolt/Shape counts. Логи копируются в docs/evidence/stage-II-*. Headless ctest содержит nc_core_contract, nc_mod_isolation и nc_event_contract. Диагностика обычной игры — mod-diagnostics.jsonl рядом с exe, обнуляется при запуске.

Логи можно открыть во время работы игры. Обычный run через dev.ps1 проверяет и exit code, и nocontent-errors.log: Doriax может вернуть 0 после закрытия окна при обработанной C++ ошибке startup.

Для отладочной сборки используй `-Config Debug` у dev.ps1 и smoke.ps1 либо `--config Debug` у CMake. Финальный список реально проверенных конфигураций смотри в VERIFICATION.md.

## Шейдеры

```powershell
.\tools\dev.ps1 -Action shaders
```

Команда использует компилятор Doriax 0.8.5, собирает варианты OpenGL и Vulkan с настройками освещения NoContent и пересобирает пакеты шейдеров Parkour и Chromatic Surface Demo. Для стороннего мода со своим пакетом SDAT повторно запусти `tools/shader_sdk.py` с исходным GLSL и актуальными `assets/shaders`. При несовпадении пакета со сборкой движка игра использует стандартный материал.

## Что находится вне проекта

- `C:/NoContent-deps/doriax-0.8.5` — исходники движка. Сборка создаёт адаптеры в своей папке.
- `C:/NoContent-build/doriax085` содержит сборки `gl`, `vk` и тесты `core`.
- `C:/VulkanSDK/1.4.357.0` — SDK.
- `C:/NoContent-deps` — скачанный подписанный установщик SDK и пробная генерация shaders. В игре эта папка не используется.
- `C:/NoContent-backups` — ZIP до Этапа I и отдельно распакованная контрольная копия. Порядок восстановления и hash — в HANDOFF.md.

Меню/сессии и настройки: [SESSIONS.md](SESSIONS.md). Регрессия интерфейса и сохранений (отдельная тестовая userdata, видимые окна):

```powershell
.\tests\sessions.ps1 -Backend gl
.\tests\sessions.ps1 -Backend vk
```

Для полноценной проверки превью тесты графических backend запускаются последовательно: первый кадр берётся из собственного активного окна. Безоконный ctest дополнен nc_session_contract. Настройка VSync передаётся в Doriax через сборочный адаптер Windows. Непроверенные Release/другая машина не считаются готовыми по факту наличия настройки.

## Этапы IV–V

Полный tools/dev.ps1 -Action test -Backend gl (или vk) запускает пять ctest и обычный/Physics/Events/Sandbox smoke. Только новую песочницу: tests/smoke.ps1 -Backend gl -Sandbox. Схемы/граф/разрешения отдельно: nc_mod_platform в headless core. Сборка по-прежнему копирует Lua/manifest/assets из исходного проекта; после изменения мода пересобрать нужный backend.

Генерация shaders теперь также включает blit для HUD на обоих backend. tests/sessions.ps1 проверяет менеджер, окно схемы, диагностику и разделение общего/сессионного профиля; GL/VK запускать последовательно ради захвата превью. Полный состав API/управления — MOD_MANAGER.md и SANDBOX.md.

ULTRAKILL arena: полный dev.ps1 test теперь содержит пять ctest и пять smoke (обычный/Physics/Events/Sandbox/Ultrakill). Только новый режим: tests/smoke.ps1 -Backend gl -Config Release -Ultrakill. Отрицательные startup-проверки дополнены параметром -Config Release. Переносимая утилита Check.ps1 -Full тоже проверяет новый режим на обоих рендерах. Для собственного кадра режима: NoContent.exe --graphics-capture --preview-key V (OpenGL; автоматическое включение и выключение клавишей — только QA).
