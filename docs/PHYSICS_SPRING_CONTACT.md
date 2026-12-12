# Physics Lib — осевой груз на пружине и статическая стена

Experimental v0, 29.10.2026. Inspector 0.5.0 и независимый мод physics_contact_lab.

## Что измеряется

В проверенном случае одна центральная distance/spring связывает неподвижный
статический якорь и один динамический груз. Нет внешних сил, body damping,
вращения, кинематических участников или второй связи динамического тела.
Масса/жёсткость и ось неизменны; зарегистрирован один неподвижный партнёр контакта,
нормаль которого параллельна оси. Используются все callbacks, включая persisted,
даже если обычный захват contact events выключен. Неизвестный партнёр, смешанные
нормали/партнёры и неподходящие условия дают явный отказ.

Jolt предоставляет действительную суммарную λ spring constraint за шаг, но здесь
нет трассы порядка всех импульсов каждой итерации contact solver. При нулевых других
силах можно восстановить **нетто** контактный импульс осевого груза из его изменения
импульса. Для определения отдельной работы нужен явно выбранный способ распределения:

```
v_bar = (v_before + v_after)/2
J_spring = actual Jolt GetTotalLambdaPosition
J_contact_net = m_eff*(v_after-v_before) - J_spring
W_spring_midpoint = J_spring*v_bar
W_contact_midpoint = J_contact_net*v_bar
ΔK = W_spring_midpoint + W_contact_midpoint

spring_channel_balance = -W_spring_midpoint - (U_after-U_before)
mechanical_loss = K_before+U_before-K_after-U_after
mechanical_loss = spring_channel_balance - W_contact_midpoint + partition_residual
```

Это **распределение нетто-работы по средней скорости шага** — соглашение диагностики,
не независимое измерение истинной работы каждого solver-импульса. Маленькая арифметическая
невязка доказывает согласованность этого распределения, а не его уникальность.
Внутри spring_channel_balance остаются физическое/численное демпфирование, особенности
порядка решения и коррекция позиции. Знак сохраняется; отрицательная величина не
обрезается и не называется отрицательной «теплотой материала».

Позиционная невязка `Δx-h*v_after` отражает отличие реального положения от простого
полного неявного шага. Здесь возможны CCD/time-of-impact, последующее движение и
коррекция позиции. Она показывается отдельно; диагностический расчёт не меняет CCD.

## Lua

```lua
local e = assert(nc.physics.get_joint(handle)).energy
if e.contact_partition_available then
    assert(e.contact_partition_estimated)
    -- e.contact_partition_status == 'midpoint_estimate'
    local partner = e.contact_partner
    local impulse = e.net_contact_impulse       -- signed N*s
    local work = e.contact_kinetic_work          -- signed J
    local spring_work = e.spring_kinetic_work    -- signed J
    local channel = e.spring_channel_balance     -- signed J, не fracture energy
    local measured_loss = e.mechanical_loss      -- signed J, положительное = потеря
    local residual = e.partition_residual        -- signed J
    local position_error = e.contact_position_residual -- m
end
```

Другие статусы: not_contact, unsupported_geometry_or_input,
multiple_partners_or_normals, non_static_partner, unregistered_partner,
numerical_mismatch. Нули при unavailable не означают проверенный нулевой импульс.
`loss_breakdown_available` для контакта остаётся false: формула закрытого пружинного
осциллятора здесь не применяется. Значения относятся к последнему шагу существующей
связи; broken-запись удерживает последний снимок.

Read-only inspect через physics_debug показывает те же поля чужих тел без права
управления. Прежние capabilities и владение сохраняются. Снимки не сохраняются как
повторно расходуемый запас энергии.

В impact_energy добавлены диагностические:
`joint_contact_midpoint_work`, `joint_spring_channel_balance`,
`joint_contact_partition_samples`. Это не дополнительные приходы external_work и
не дополнительная потеря в balance(). Один общий journal содержит агрегат один раз,
не отдельный запас на каждый контакт/мод. Мод может сохранить событие, чтобы видеть
краткий удар после отскока. Стандартный кольцевой буфер ограничен.

## Полигон для пользователя

[Запустить контакт пружины.cmd](../Запустить%20контакт%20пружины.cmd) в папке игры:
отдельный профиль userdata-spring-contact/sessions/contact; старые сессии не меняются.
Обычный мод physics_contact_lab и карта physics_contact_lab.lab, без зависимости
терминала/компилятора/моста. Нужный Inspector включает помощник запуска.

- N — запустить груз; повторное N — следующий опыт в состоянии READY.
- 1–4 — .5/1 Hz и restitution 0/1; R — пересоздать опыт; C — свободная камера/обзор.
- HUD слева сверху фиксирует первый контактный journal текущего запуска.
  Старые события отсекаются по tick запуска. В Q → Inspector можно исследовать тело.
- Стальной шар и бетонная стенка имеют настоящие коллайдеры. Пружина — связь Jolt;
  линия витков — декорация, не второй force solver. Гравитация груза и body damping
  выключены, чтобы опыт оставался осевым. Стенка намеренно не дробится.
- При перезапуске лаборатория перестраивает только собственные три тела. Это
  повторяемый калибровочный опыт, не сохранение/воспроизведение всей траектории.

## Граница зрелости

Все острова со связями сохраняют limitation 32 и нулевой доступный damage budget.
Ни midpoint work, ни весь residual нельзя тратить на обломки. Физическая доля
повреждения бетона ещё не откалибрована. Следующий этап требует solver-level
разделения порядка работ/стабилизации, а не произвольного процента от этих чисел.
FEM и универсальная модель контактного разрушения не объявляются реализованными.

[Измерения и проверки](evidence/physics-spring-contact/VALIDATION.md) ·
[Закрытый осциллятор](PHYSICS_SOLVER_LOSSES.md) · [Debug API](PHYSICS_DEBUG_API.md).

## Обновление Lab 0.2.0 / Inspector 0.6.0

Рядом с midpoint теперь показана фактически измеренная работа solver-вызовов
пружины, включая warm-start, и оставшаяся часть ΔK. Это уменьшает неопределённость,
но remainder ещё не является измеренной диссипацией бетона. Ограничение 32 остаётся.
[Новые поля и сравнение с контролем](PHYSICS_CONSTRAINT_WORK.md).
