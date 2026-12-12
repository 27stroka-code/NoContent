# Воспроизводимая сборка и тесты

## NoContent

Из `C:/NoContent`:

```powershell
./tools/dev.ps1 -Action build -Backend gl -Config Release
./tools/dev.ps1 -Action build -Backend vk -Config Release
```

Нужны Visual Studio 2022, CMake и установленный Doriax. Исходники `C:/Doriax/engine` не изменены. Для Vulkan используется SDK 1.4.357.0.

## Java

Из `C:/NoContent/integrations/minecraft`, с JAVA_HOME на JDK 21 x64:

```powershell
./gradlew.bat :client:build :companion:build :companion:runGameTestServer --console=plain
```

Версии: MC 1.21.1, NeoForge 21.1.238, ModDevGradle 2.0.148, Gradle 9.2.1. `common` содержит единый codec и регистратор optional payload. Его JAR вложен в client/companion с одинаковыми координатами Jar-in-Jar: при совместном запуске NeoForge выбирает одну копию. Это предотвращает JPMS split-package и повторную регистрацию канала. Механизм упаковки: https://github.com/neoforged/ModDevGradle#jar-in-jar.

JAR выходят в `client/build/libs` и `companion/build/libs`. Не копируй Java JAR непосредственно в NoContent/mods: это каталог Lua-модов.

## Отдельный разработческий стенд

`tools/minecraft/prepare_profile.py` создаёт новый профиль из winterF.zip, проверяя SHA-256 архива и каждого оригинального JAR. `audit_pack.py` воспроизводит статическую опись; `attach_loader_result.py` добавляет фактический ModList без вывода аккаунтов. `apply_profile_fixes.py` применяет только описанный EntityCulling whitelist.

```powershell
./gradlew.bat :client:runClient -PprofileDir=C:/NoContent-build/minecraft-profiles/winterF -PbridgeEndpoint=C:/NoContent-build/minecraft-test-userdata/minecraft/endpoint.json -PworldQa --console=plain
```

`-PworldQa` предназначен только для QA: создаёт новый локальный мир и серверную каменную площадку на Y=150, чтобы зимняя генерация не заклинивала игрока в месте появления. Мир, серверные столкновения, обработка ввода и рендер настоящие. Этот режим не используется в пользовательском профиле и не выдаёт авторизацию на внешнем online-сервере.

NoContent QA-аргументы: `--minecraft-smoke` (реальные кадры и переход экрана по клику), `--minecraft-world-smoke` (реальное движение), `--minecraft-companion-smoke` (выдача права через операторскую команду собственного тестового мира, согласование, рывок/прыжок, подтверждённые выстрел/удар, инвентарь и отзыв). Для них NC_USERDATA должен указывать на отдельную папку без автозапуска второго лаунчера. Ошибки читаются из nocontent-errors.log: один лишь код завершения EXE не гарантирует прохождение.

C++ contract-тесты запускаются через CTest. Java GameTests проверяют реальные серверные коллизии, запрет без права, лимит оружия, парирование, lease и generation. Полноценная приёмка на сервере друзей, испытания двух клиентов, голоса и всего контента winterF отдельны от этих тестов.

`--minecraft-attach-smoke --legacy --gi off` проверяет подключение к уже запущенному
адаптеру и получение не менее 20 настоящих кадров в NoContent. В отличие от старого
`--minecraft-smoke`, эта проверка не отправляет команды отключения от мира, клики
или команды движения. Для проверки существующего пользовательского клиента
NC_USERDATA должен совпадать с каталогом endpoint, который читает его адаптер.

`--minecraft-mode-smoke --legacy --gi off` отправляет V через обычный обработчик
NoContent и подтверждает включение и выключение серверного режима. Команды
`/ncbridge allow` не отправляются. Для проверки автоматического доступа владельца
запускать Java `:client:runClient -PownerQa` с отдельным `profileDir` и
`bridgeEndpoint`: создаётся отдельный survival-мир с выключенными читами, затем
проверяется отсутствие прав оператора. Этот QA-флаг не используется в игровом
winterF пользователя. Свидетельства — `docs/evidence/minecraft-singleplayer/`.
