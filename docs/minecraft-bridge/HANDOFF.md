# Продолжение разработки Minecraft Bridge

Сначала прочитай README.md, validation.md, performance.md, architecture.md и capability-contract.md. Ранги ULTRAKILL полностью удалены по отдельному запросу пользователя — не возвращать.

Исходники NoContent: C:/NoContent. Бинарные сборки: C:/NoContent-build/gl/Release и vk/Release. Готовая игра: C:/NoContent-Portable/NoContent. Подготовленный пользовательский Java/Prism-профиль: C:/NoContent-Minecraft-Bridge. Разработческий профиль с companion: C:/NoContent-build/minecraft-profiles/winterF. QA userdata: C:/NoContent-build/minecraft-test-userdata. Исходные 73 JAR и C:/Users/user/Downloads/winterF.zip не изменены.

C++: src/minecraft/BridgeSession.*, src/client/ClientBridge.*, src/doriax/MinecraftView.cpp, WorldView.*, Presentation.cpp, src/main.cpp. Lua: mods/minecraft_bridge, minecraft_server_compat и remoteStep в ultrakill/client/main.lua. Java: integrations/minecraft/{client,companion,common}, JDK 21. Common Wire — отдельная библиотека внутри обоих JAR, одна регистрация optional payload в одном JVM. Companion хранит ограничения оружия/stamina отдельно от generation сессии.

Подтверждены полный локальный запуск и базовое управление/GUI, серверные grant/motion/fire/punch, присед/высота камеры, GL/VK, изоляция и regression-проверки. Большой внешний контракт winterF ещё не принят; точные незакрытые пункты перечислены в validation.md. Не объявлять все 73 мода полностью совместимыми по одному входу.

Следующая содержательная работа: dedicated-сервер + обычный второй клиент, реальные серверные настройки и online-вход пользователя; затем предсказание/коррекции расширенного движения, полноценные world FX/weapon adapters и сценарии конкретных модов. Исходники установленного Doriax и оригинального ULTRAKILL не трогать. Пользователь разрешил Java runtime; адрес и точный NeoForge сервера пока неизвестны.

Запуск QA создаёт собственный новый мир и площадку, не меняя пользовательские миры. Логи ошибок обязательны к проверке: один exit=0 не означает PASS. Не завершать чужие процессы; свои Java/NoContent QA процессы отличать по точному пути, PID, времени создания и аргументам. После тестов runtime нужно закрыть, чтобы не оставлять большой Java-процесс.

Секрет endpoint и учётные записи Prism не читать и не упаковывать. Пакет строить по whitelist package-manifest.csv. Разработческие Gradle-кэши, Minecraft assets/accounts/сохранения и исходный winterF.zip в NoContent.zip не включать.
