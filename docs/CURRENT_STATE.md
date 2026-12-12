# NoContent — исходное состояние на 6 сентября 2026

Аудит выполнен до замены стартового кода. Источник истины — локальный `C:/Doriax/engine`.

## Что было

- `C:/NoContent/main.cpp`: 17 строк, глобальные Scene и Image, один DORIAX_INIT, бирюзовый фон и doriax.png.
- `lua/main.lua`: только закомментированный print.
- Собственного CMake нет. Cache `C:/NoContent-build/gl` настроен от `C:/Doriax/engine`, APP_NAME=NoContent, PROJECT_ROOT=C:/NoContent, VS 2022 x64.
- Повторная Debug-сборка OpenGL успешна. Пробный скрытый запуск жив. В папке найден runtime3.log от 28 августа с missing shader `ui:Tex,Vc4`; это старый лог, а не доказательство ошибки нового запуска. Видимая исходная сцена на этом этапе не подтверждена.
- Vulkan-папки не было. Пробная configure остановилась: Vulkan SDK не найден.
- Assets: doriax.png и два glsl410 UI .sdat. Mesh и Vulkan variants отсутствуют. Встроенные glsl410.h/spirv10.h возвращают пустую строку.
- Ядра мира, модов, manifest, nc API, тестов и документации не было.

## Проверенный локальный API

Shape::createBox(width,height,depth), Mesh::setColor/setReceiveLights, Camera::setPerspective/setPosition/setTarget/activate; Scene::setCamera(Entity), Engine::setScene, onUpdate/onDraw/onViewDestroyed/onShutdown, System::quit, ShaderPool::getMissingShaders.
Shape(scene) создаёт владеющую EntityHandle. Деструктор удаляет entity. Копия — наблюдатель. Scene должна жить дольше всех её handles; присваивания handles обходить через unique_ptr.

Engine создаёт свой Lua state до init, LuaBinding вызывает luaL_openlibs и регистрирует движковые классы. Lua — **5.4.7**. Это не sandbox для публичных модов.

Движковый CMake рекурсивно подбирает все .cpp проекта, но в конце имеет `ProjectBuild.cmake` hook. В нём можно задать явные исходники и отдельные tests, не редактируя движок.

## Сверка с гайдом

Прочитан `C:/Users/user/Downloads/NoContent_CPP_Lua_Doriax_Vulkan_OpenGL_Guide.docx`.
Гайд опирается на публичный commit `6c94527b361cea532e118811d0a9dae8f9f64e3d`; локальную версию так идентифицировать нельзя. И в C:/Doriax, и в C:/NoContent нет .git. Нельзя приписывать им этот commit.
Основные проверенные сигнатуры Shape/Camera/EntityHandle и порядок Lua init совпадают. Конкретных несовпадений этих сигнатур не обнаружено. ServerWorld, nc.spawn и mod contract в гайде — предлагаемые интерфейсы, локально их ещё нет. Lua VM из гайда не подходит как публичный mod API без ограничения доступа. GL-сборка из гайда не подтверждает валидность shader binaries для новой mesh-сцены; Vulkan SDK локально отсутствует.

## Идентификация движка без Git

SHA256 до изменений (движок обновлять не планируется):

| Файл относительно C:/Doriax/engine | SHA256 |
| --- | --- |
| CMakeLists.txt | C745891A6D95B459BE752C0142AC2CD4826C951105CA695F916B0CC4D9D2D50F |
| core/Engine.h | 669FB7D66FA6352B098822445F98ABE27A007F90934AFD888202E00FB9197CEB |
| core/object/EntityHandle.cpp | 65D2560DCEF87133926274FD35CDC7A9C3C183A3286BDF849B71116CBC852717 |

## Риски, определившие baseline

1. Случайный второй main()/DORIAX_INIT из рекурсивного glob: явный список production sources.
2. Раннее уничтожение Shape или Scene: один адаптер с явным порядком ownership.
3. Запуск модов в движковом Lua открывает Scene/Engine/io/os: отдельный ограниченный state NoContent.
4. Отсутствие SDK и shader variants: проверять configure, build и runtime отдельно.
5. В VulkanContext требуется VK_EXT_descriptor_buffer; успешная компиляция ещё не гарантирует совместимость GPU.

Исходные файлы и вывод исходных проверок сохранены в `docs/evidence`. Итоговые результаты — в `docs/VERIFICATION.md`.
