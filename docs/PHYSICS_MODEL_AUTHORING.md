# Создание физических моделей

Контракт experimental v0. Для Lua-автора достаточно готовых моделей;
формулы в Lua не нужны. [Каталог](PHYSICS_MODELS.md) объясняет применимость.

## Обычный мод

1. Зарегистрировать prefab обычным JSON: физические shapes отдельно от visual.
2. Добавить capability physics_models. Для регистрации своих материалов отдельное разрешение не нужно.
3. Зарегистрировать собственный namespaced материал с SI-механикой.
4. Создать тело через create_body и назначить модель.
5. Подписаться на physics:result; не пытаться принимать решение о fracture в UI.
6. При перезапуске получить сохранённые тела/модели, не создавать дубль.

Готовый пример — `examples/physics_lib_demo`. Он использует только публичные
API, в том числе регистрацию действий R/B, prefab, nc.materials, nc.physics,
nc.world, nc.files. Публичные presets — зарегистрированные world templates
и Lua recipes этого формата, не отдельный несовместимый конфиг физики.
Автовыбор standard rigid/contact уже есть; материал сам по себе не включает
разрушение или воду без явной геометрии/настроек.

## Доверенная серверная C++ модель

`IPhysicsModel` вызывается только authority-фазой между Jolt jobs.
Реализация является частью доверенного связанного серверного модуля.
Внешний DLL ABI/loader пока не предоставлен. Не регистрируйте C++ через
Lua и не загружайте произвольные библиотеки из ZIP.

```cpp
#include "physics/Server.h"

class ExampleForce final : public nc::physics::IPhysicsModel {
    nc::physics::PhysicsModelDefinition definition_;
public:
    ExampleForce() {
        definition_.id = "my_module:force";
        definition_.owner = "my_module";
        definition_.domain = "force";
        definition_.order = 5;
        definition_.description = "Constant external force, not gravity";
        definition_.parameters["newtons"] = {2.0, 0.0, 10000.0, "N"};
    }
    const nc::physics::PhysicsModelDefinition& definition() const override { return definition_; }
    nc::physics::PhysicsInteractionResult evaluate(
        const nc::physics::PhysicsInteractionContext& context,
        const nc::physics::PhysicsModelParameters& parameters,
        nc::physics::ModelState& state) const override {
        nc::physics::PhysicsInteractionResult result;
        if (context.body.motion != nc::BodyMotion::dynamic) return result;
        state.values["evaluations"] += 1;
        result.forces.push_back({{nc::physics::number(parameters, "newtons"), 0, 0}});
        return result;
    }
};
// world.physicsModels().registry().registerModel(
//     std::make_shared<ExampleForce>(), "my_module");
```

Hooks: definition → initialize → evaluate → serialize/restore → removed.
initialize возвращает nullptr или стабильную строку ошибки; restore возвращает
bool и обязан проверить размер, значения и версию собственного состояния.
Не сохраняйте native handles/указатели solver. JSON хранит bounded numeric
state и zones; дополнительные бинарные геометрические payload требуют
отдельного versioned backend-контракта.

## Владение и порядок

ID должен начинаться `owner:`. core namespace защищён. До 128 определений,
до 48 параметров на модель; число/строка/bool с default, min/max, units.
Unknown fields/несовпадение типа не молча игнорируются. Реестр отдаёт
shared_ptr<const IPhysicsModel>; определение должно оставаться неизменным.

domain force исполняется до solver; analysis и damage — после контактов;
adapter только настраивает Jolt. order сортирует внутри фазы, handle
обеспечивает стабильный порядок одинакового приоритета. exclusive channel
не допускает конфликтующих назначений на одно тело. Состояние принадлежит
отдельному экземпляру, не общей реализации модели.

`Server::cleanup(owner)` снимает и чужие назначения на модели выгружаемого
provider, прежде чем удалять определения. Owner тела управляет назначением,
не owner произвольной чужой сущности. Снятие spring adapter удаляет его связь.
Уничтожение тела снимает модели и связанные joints.

## Потоки, ошибки, геометрия

Collision listener проксирует прежние Doriax callbacks и записывает только
ограниченные контактные records под mutex. Он не вызывает Lua, не создаёт
сущности и не меняет модели. Вне callbacks backend выполняет commands.
Оценка контактного импульса — штатный Jolt EstimateCollisionResponse,
допускающий работу на этом этапе; ограничения описаны в каталоге.

Модель должна выдавать конечные ограниченные силы. Server ограничивает их
число и величину; ошибки — отказ команды либо internal error для нарушенного
native контракта. У trusted C++ нет защиты от доступа к памяти/процессу.
Формулы пишите как чистые вычисления над context, не как Jolt world mutation.

Broadphase/narrowphase/shapes не равны render mesh. Для контакта используйте
физическую геометрию и локальные координаты: `unrotate(rotation, point-position)`.
Damage zones описывают состояние, fracture recipes — заменяющую геометрию.
Не обещайте per-face material, если backend использует общий материал тела.
Сетевой клиент визуализирует server prefab/damage/result, не повторяет solver.

## Обязательная проверка новой модели

- Аналитический случай или воспроизводимый численный эталон с допусками.
- Изменение dt и оценка сходимости; проверка законов сохранения, где применимы.
- Отсутствие двойной гравитации/трения/контактного импульса.
- Несколько назначений, конфликт channel, invalid args, owner/unload.
- Save/restore, старые/новые frames, geometry IDs и пределы payload.
- Native OpenGL/Vulkan с тем же серверным результатом в разумном допуске.
- Раздельное описание математической модели, численного solver, визуализации.

Не делайте вывод о достоверности настоящего материала только из зелёных тестов.
