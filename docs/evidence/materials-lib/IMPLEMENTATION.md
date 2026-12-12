# Materials Lib — файлы и архитектурный аудит

Дата работы: 28.10.2026. Результат проверки и установки фиксируется отдельно в
`VALIDATION.md`; этот список не утверждает прохождение тестов.

## Новые файлы

| Файл | Назначение |
|---|---|
| src/materials/MaterialTypes.h | Общие Physical / SurfaceMaterial / Definition / Instance / Overrides |
| src/materials/MaterialRegistry.h, .cpp | Центральный реестр, ownership, validation, snapshots, fallback, budgets |
| src/materials/LuaMaterials.h, .cpp | Строгий Lua parser и выдача копий определений |
| src/server/WorldMaterials.cpp | Публикация и применение к существующим сущностям |
| src/doriax/MaterialRenderer.h, .cpp | Общий адаптер PBR/TexturePool для GL и Vulkan |
| src/doriax/WorldMaterials.cpp | Подключение материалов к частям сущностей и GLB-моделей |
| src/session/MaterialsJson.h, .cpp | Совместимое сохранение ID и sparse overrides |
| src/tests/MaterialsChecks.h, .cpp | Проверка настоящих Jolt/GPU/WorldSceneCapture |
| tests/materials_lib_tests.cpp | Headless C++/Lua ownership, validation, physical independence, unload, persistence |
| tools/build_materials_shaders.py | Дополнительные normal/alpha варианты штатной цепочкой |
| tools/test_materials_native.py | Изолированная проверка реальной игры и ZIP-ресурсов |
| examples/materials_lib_v0/* | Независимый демонстрационный мод и маленькие тестовые PNG |
| docs/MATERIALS_LIB.md | Контракт для сторонних моддеров |

## Изменённые файлы

| Файл | Изменение |
|---|---|
| src/mods/MaterialResources.h | Переиспользование общей SurfaceMaterial вместо второго визуального контракта |
| src/mods/MaterialResources.cpp | Бюджет shader variants для расширенного набора PBR |
| src/mods/ModFileSystem.h | Безопасное shared-владение ресурсами материалов |
| src/mods/ModRegistry.cpp | Capability materials |
| src/client/ClientBridge.h, .cpp | nc.materials / nc.entity bindings и cleanup владельца |
| src/server/World.h, .cpp | Instance на сущности, реестр сессии, восстановление |
| src/server/PhysicsBackend.h | Универсальный opt-in адаптер обновления mass/contact properties |
| src/doriax/DoriaxPhysics.h, .cpp | Живые Jolt mass/inertia/friction/restitution без новой физической модели |
| src/doriax/ShaderSDK.h, .cpp | Безопасные пакеты Surface SDK у runtime-материалов |
| src/doriax/WorldView.h, .cpp | Визуальная синхронизация без зависимости от движения объекта |
| src/session/SessionStore.cpp | Optional материал в старом совместимом формате session.json |
| src/main.cpp | Только opt-in native QA hook |
| ProjectBuild.cmake, cmake/CoreTargets.cmake | Новые модули и тестовый target |
| tools/build_world_gi.py | Выделена переиспользуемая сборка выбранных mesh-вариантов |
| tools/build_hdr.py | Возможность обработать только добавляемые варианты |
| assets/shaders/mesh_*.sdat | Дополнительные нормали/alpha; существующие варианты не заменяются |

## Сохранённые границы

Исходники `C:/Doriax/engine` не менялись. Один World, один Jolt backend, один
рендерер Doriax на выбранном бэкенде. Q Workspace не модифицирован. Материалы
не реализуют свою систему света, разрушения, исполнения C++, нагрева или физики.
Старые моды и старые material JSON продолжают использовать существующие пути.
