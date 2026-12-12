# Physics Lib — измерение работы solver-вызовов связи

Experimental v0, 29.10.2026. Inspector 0.6.0, Spring Contact Lab 0.2.0.

## Что изменилось

Для обычных spring/distance используется тонкая NoContent-обёртка TwoBodyConstraint.
Исходная Jolt-связь выполняет ту же операцию ровно один раз, результат bool сохраняется.
Перед и после вызова измеряется K двух участвующих динамических тел — поступательная
и вращательная, по фактическим скоростям и тензору инерции. Кинематические/статические
тела не включаются в динамическую K. Исходники Doriax и Jolt не редактируются.
Обёртка имеет пользовательский subtype User1; публичный NoContent type остаётся spring/distance.

Отдельно суммируются изменения K в:

- WarmStartVelocityConstraint: предварительные импульсы прошлого шага;
- SolveVelocityConstraint: последовательные поправки импульса;
- SolvePositionConstraint: только изменение K из-за коррекции позы/ориентации.

Последняя величина не означает всю работу стабилизации: изменения потенциальной
энергии и координат рассматриваются отдельно. Счётчик position-вызовов может быть
ненулевым даже при нулевой работе (пружина с frequency>0 не меняет позу этим вызовом).
Настройка/острова/shape notifications, debug draw и solver settings делегируются;
состояние обёртки отделено от внутренней связи. В World добавлен только один
solver constraint; исходная связь не добавляется вторым экземпляром.

## Контракт измерения

Это изменение механической K при **фактической операции дискретного решателя**,
а не измерение непрерывной микроскопической работы материала. Warm-start и
последующие поправки могут добавлять/забирать энергию и частично компенсироваться.
Нельзя пропускать warm-start или складывать его второй раз с уже суммированным полем.

Агрегаты ограничены несколькими числами и счётчиками на связь, полного лога
итераций нет. Сброс/чтение — на authority thread, когда jobs остановлены.
Во время solver-вызова соблюдается разделение тел островным scheduler Jolt:
поправки разных связей к одному телу не должны выполняться одновременно.
Отдельных mutex/выделений памяти в измеряющем вызове нет.

У HeadlessJolt/JoltAccess есть внутренний C++ constructor-параметр auditConstraints
для контрольных тестов без обёртки. В игровом adapter по умолчанию true; Lua,
графические настройки и отдельные клиенты не переключают этот режим. Это не новый
публичный gameplay API или сертификация Jolt binary-scene serialization.
NoContent сохраняет прежние описания/состояния тел и связей, восстанавливает обёртки
и пересчитывает измерения на новом шаге, не сериализуя «запас работы».

## Lua: существующие get_joint / inspect

В joints[].energy добавлены:

| Поле | Значение |
|---|---|
| solver_work_available | Есть конечные данные хотя бы warm-start/velocity-вызова |
| solver_work_limited | В наблюдаемых вызовах достигался предел скорости |
| solver_warm_start_work | signed J, отдельная сумма warm-start |
| solver_velocity_work | signed J, только velocity solve, без warm-start |
| solver_position_kinetic_work | signed J, изменение K в position solve |
| solver_warm_start_calls / solver_velocity_calls / solver_position_calls | Число вызовов за шаг |
| contact_remainder_available | Узкая осевая схема позволяет посчитать остаток |
| contact_remainder_work | signed J, ΔK груза минус измеренная работа его связи |
| traced_spring_channel_balance | signed J, −измеренная работа связи −ΔU |

```lua
local e = assert(nc.physics.get_joint(handle)).energy
if e.solver_work_available then
    local work = e.solver_warm_start_work + e.solver_velocity_work
                 + e.solver_position_kinetic_work
end
```

Нули при unavailable не считаются измерением. Измерения — за последний шаг связи;
после broken запись удерживает последний снимок. Общий estimated остаётся true:
счётчики фактических операций не превращают всю физическую модель в точную.
Для fixed/hinge/slider это расширение ещё не включено, прежняя диагностика сохраняется.

## Контактный остаток

Для прежнего допустимого осевого контакта со статической стеной вычисляется:

```
W_joint = W_warm + W_velocity + W_position_kinetic
W_remaining = K_after - K_before - W_joint
spring_channel_traced = -W_joint - (U_after-U_before)
mechanical_loss = spring_channel_traced - W_remaining
```

K берётся целиком по реальному телу, не из одного скалярного компонента скорости.
Remainder включает всё оставшееся между граничными состояниями при выполненных
ограничениях: контактный solver, CCD и позиционные эффекты вне связи. Он ещё не
разделён на физическое рассеяние контакта, стабилизацию и численные потери.
Поэтому название remainder принципиально, это не готовая fracture energy.
Достижение скорости в наблюдаемых spring-вызовах запрещает этот вывод. Отсутствие
метки limited само по себе не сертифицирует все прочие стадии физического шага.

Предыдущие midpoint-поля сохранены для сравнения. Они больше не подменяют измерение
работы связи. В контролируемом опыте, например, warm≈−18.2138 J, velocity≈−4.84241 J,
остаток≈−17.3052 J, а midpoint-контакт≈−26.4284 J. Различие видно непосредственно.

Journal impact_energy дополнен диагностическими агрегатами:
joint_solver_work_samples, joint_solver_warm_start_work, joint_solver_velocity_work,
joint_solver_position_kinetic_work, joint_contact_remainder_samples,
joint_contact_remainder_work. Warm и velocity в journal также отдельны.
Эти поля **не добавляются** к external_work и не вычитаются повторно из balance:
они описывают изменения, уже присутствующие в K_after/ΔU.

## Ограничения и интерфейс

Все острова со связями сохраняют limitation 32 и нулевой допустимый damage budget.
Трассировка уменьшает неопределённость, но не даёт права считать весь remainder
разрушением бетона. Удалённая пружина пока не получает новый recoil из этих чисел.
Калибровка сохранённой потенциальной энергии при разрыве — отдельная задача.

Inspector 0.6.0 показывает стадии работы, счётчики и остаток. Lab 0.2.0 в прежнем
компактном HUD сравнивает remainder с midpoint и показывает фактическую работу
связи/warm-start. Controls N, 1–4, R, C не изменены. Публичные права владения и
capabilities прежние. Snapshot freeze/export сохраняют обычный read-only смысл.

[Результаты и контроль без обёртки](evidence/physics-constraint-work/VALIDATION.md) ·
[Полигон](PHYSICS_SPRING_CONTACT.md) · [Roadmap](PHYSICS_LIB_V1_ROADMAP.md)
