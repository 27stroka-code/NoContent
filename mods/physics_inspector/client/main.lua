-- Independent read-only tool. No gameplay bindings, solver or window manager.
local ws=nc.workspace
local s={bodies={},selected=nil,data=nil,last=nil,tab='body',page=0,listPage=0,event=nil,follow=true,frozen=false,timer=0,actions={},widgets={},status='Выберите тело. Только чтение.'}
local render,refresh
local function num(v)return type(v)=='number' and string.format('%.7g',v) or tostring(v)end
local function vector(v)return v and string.format('(%.5g, %.5g, %.5g)',v.x,v.y,v.z) or 'нет данных'end
local function sorted(t)local keys={};for k in pairs(t or {})do keys[#keys+1]=k end;table.sort(keys);return keys end
local function reasons(mask)
 local names={{1,'незарегистрированное тело'},{2,'оценочная работа контакта с движущейся опорой'},{4,'момент: неподдержанный тензор инерции'},{8,'гироскопический интегратор'},{16,'ограничитель скорости'},{32,'связи: баланс не сертифицирован для разрушения'},{64,'переполнение контактов'},{128,'нечисловой баланс'},{256,'состояние тела недоступно'}}
 local out={};for _,v in ipairs(names)do if (math.floor(mask or 0)&v[1])~=0 then out[#out+1]=v[2]end end
 return #out>0 and table.concat(out,', ') or 'явных ограничений нет; величины оценочные'
end
local function lines()
 local out={};local function line(v)out[#out+1]=v end
 local d=s.data;if not d then line('Выберите объект из списка или под прицелом.');return out end
 line('Entity '..d.entity..' | tick '..d.tick..(s.frozen and ' | СНИМОК' or ' | LIVE'))
 if s.tab=='body' then
  local b=d.body
  if not b then line('Тело удалено. События доступны в пределах серверного буфера.');b=s.last and s.last.body;if b then line('Параметры ниже — последний живой снимок, tick '..s.last.tick)end end
  if not b then return out end
  local meta=d.body and d or s.last
  line('Владелец: '..meta.owner);line('Prefab: '..meta.prefab);line('Материал: '..(meta.material~='' and meta.material or '[свойства prefab, без Materials ID]'))
  line('Режим: '..b.motion..' | сон: '..tostring(meta.sleeping));line('Масса: '..num(b.mass)..' kg | объём: '..num(b.volume)..' m³')
  line('Позиция: '..vector(b.position));line('Центр масс: '..vector(b.center_of_mass))
  line('Скорость: '..vector(b.velocity)..' m/s');line('Угловая скорость: '..vector(b.angular_velocity)..' rad/s')
  line('Обратный мировой тензор инерции, 1/(kg·m²):')
  local a=b.inverse_inertia;for i=1,9,3 do line(num(a[i])..'  '..num(a[i+1])..'  '..num(a[i+2]))end
  local det=a[1]*(a[5]*a[9]-a[6]*a[8])-a[2]*(a[4]*a[9]-a[6]*a[7])+a[3]*(a[4]*a[8]-a[5]*a[7])
  if det>1e-30 then
   line('Мировой тензор инерции, kg·m²:')
   local cof={a[5]*a[9]-a[6]*a[8],a[3]*a[8]-a[2]*a[9],a[2]*a[6]-a[3]*a[5],a[6]*a[7]-a[4]*a[9],a[1]*a[9]-a[3]*a[7],a[3]*a[4]-a[1]*a[6],a[4]*a[8]-a[5]*a[7],a[2]*a[7]-a[1]*a[8],a[1]*a[5]-a[2]*a[4]}
   for i=1,9,3 do line(num(cof[i]/det)..'  '..num(cof[i+1]/det)..'  '..num(cof[i+2]/det))end
  else line('Тензор необратим: статическое тело или заблокированные оси.')end
  line(b.force_sample_available and ('Сила до последнего шага: '..vector(b.sampled_force)..' N') or 'Сила: снимок пока недоступен')
  line('Момент до шага: '..vector(b.sampled_torque)..' N·m')
  if b.torque_work_available then
   line('Работа момента за шаг '..num(b.energy_sample_dt)..' s: '..num(b.torque_work)..' J')
   line(b.torque_work_supported and 'Учёт момента: поддержан для сферического тензора.' or 'Учёт момента: оценка, не разрешает разрушение.')
  else line('Работа момента: снимок пока недоступен.')end
  line('Сила включает гравитацию и AddForce; контактные импульсы — во вкладке событий.')
 elseif s.tab=='models' then
  for _,m in ipairs(d.models)do
   line(m.model..' # '..m.handle..' | '..m.owner)
   for _,k in ipairs(sorted(m.parameters))do line('  '..k..' = '..num(m.parameters[k]))end
   for _,k in ipairs(sorted(m.state))do
    local value=m.state[k];if type(value)=='table'then local z={};for _,v in ipairs(value)do z[#z+1]=num(v)end;line('  zones = '..table.concat(z,', '))
    else line('  '..k..' = '..num(value))end
   end
  end
  if #d.models==0 then line('Нет активных моделей; для удалённого тела закрепите снимок заранее.')end
 elseif s.tab=='joints' then
  for _,j in ipairs(d.joints)do
   line(j.type..' # '..j.handle..' | '..j.a..' ↔ '..j.b..' | '..j.owner)
   line('  реакция '..num(j.force)..' N / порог '..num(j.break_force)..' N')
   line('  момент '..num(j.torque)..' N·m / порог '..num(j.break_torque)..' N·m')
   line('  разрыв: '..tostring(j.broken)..' | координата '..num(j.coordinate))
   if j.flexure then
    local f=j.flexure
    line('  изгиб '..num(f.bending_moment_nm)..' Н·м | кручение '..num(f.twist_moment_nm)..' Н·м')
    line('  пластический поворот '..num(math.deg(f.plastic_travel_rad))..'°')
   end
   if j.structural then
    local section=j.structural
    line('  сечение '..num(section.area_m2*1e6)..' мм² | '..section.material)
    if section.fatigue_damage then line('  усталость '..num(section.fatigue_damage*100)..'%') end
    if section.sample_available then
     line('  осевая нагрузка '..num(section.axial_force_n)..' Н | '..num(section.axial_stress_pa/1e6)..' МПа')
    end
   end
   line('  частота '..num(j.frequency)..' Hz | damping '..num(j.damping))
   local broken=j.break_energy
   if broken and broken.recorded then
    line('  Разрыв на шаге '..tostring(broken.tick)..'; движение '..num(broken.released_motion)..' J')
    line('  Отдача: '..tostring(broken.release_status)..' | запрос '..num(broken.requested_motion)..' J')
    if broken.release_status=='applied' then
     line('  Импульс '..num(broken.release_impulse)..' N·s; реакция опоры '..vector(broken.support_impulse))
    end
    if broken.available then
     line('  Снятая энергия пружины '..num(broken.retired_potential)..' J (оценка)')
     line('  Неразрешённая потеря '..num(broken.unresolved_loss)..' J; бюджет разрушения 0 J')
    else line('  Запас энергии разрыва неизвестен для этой связи; нулевые поля не означают измеренный ноль.')end
   end
   local e=j.energy
   if e and e.available then
    line('  Энергия за шаг, ОЦЕНКА: '..num(e.potential_before)..' → '..num(e.potential_after)..' J')
    line('  Жёсткость '..num(e.stiffness)..' N/m | демпфирование '..num(e.damping_loss)..' J')
    line('  Работа привода '..num(e.motor_work)..' J | включён '..tostring(j.motor_enabled))
    line(e.support_work_available and ('  Работа кинематической опоры '..num(e.support_work)..' J') or '  Работа опоры: для этой связи оценка недоступна.')
    if e.loss_breakdown_available then
     line('  Разделение потерь: '..tostring(e.loss_status))
     line('  Дискретный баланс: физический демпфер '..num(e.damping_loss)..' J')
     line('  Потери решателя '..num(e.numerical_loss)..' J | невязка '..num(e.balance_residual)..' J')
    else line('  Разделение потерь недоступно: '..tostring(e.loss_status or 'not_sampled'))end
    if e.solver_work_available then
     line('  Solver: warm-start '..num(e.solver_warm_start_work)..' J; итерации '..num(e.solver_velocity_work)..' J')
     line('  Вызовы warm/velocity/position '..num(e.solver_warm_start_calls)..' / '..num(e.solver_velocity_calls)..' / '..num(e.solver_position_calls))
     line('  Изменение K при коррекции позы '..num(e.solver_position_kinetic_work)..' J; предел скорости '..tostring(e.solver_work_limited))
    end
    if e.contact_remainder_available then
     line('  Остаток после измеренной работы связи '..num(e.contact_remainder_work)..' J')
     line('  Канал пружины по trace '..num(e.traced_spring_channel_balance)..' J; не измерение повреждения.')
    end
    if e.contact_partition_available then
     line('  Контакт: midpoint_estimate | тело '..tostring(e.contact_partner))
     line('  Импульс пружины / контакта '..num(e.spring_impulse)..' / '..num(e.net_contact_impulse)..' N·s')
     line('  Работа пружины / контакта '..num(e.spring_kinetic_work)..' / '..num(e.contact_kinetic_work)..' J')
     line('  Баланс канала пружины '..num(e.spring_channel_balance)..' J | полная потеря '..num(e.mechanical_loss)..' J')
     line('  Невязка разделения '..num(e.partition_residual)..' J | позиционная '..num(e.contact_position_residual)..' m')
     line('  Оценка по средней скорости шага; не энергия повреждения.')
    elseif e.loss_status=='contact' then
     line('  Контактное разбиение недоступно: '..tostring(e.contact_partition_status))
    end
    line('  Бюджет разрушения связанных островов пока заблокирован.')
   else line('  Энергия связи: снимок недоступен или тип пока не поддержан.')end
  end
  if #d.joints==0 then line('Связей нет. События разрыва смотрите во вкладке событий.')end
 else
  local eligible={};for _,e in ipairs(d.events)do if s.tab~='energy' or (e.kind=='impact_energy' or e.kind=='joint_broken')then eligible[#eligible+1]=e end end
  if #eligible==0 then line('Событий нет в ограниченном серверном буфере.');return out end
  s.event=s.follow and #eligible or math.max(1,math.min(s.event or #eligible,#eligible))
  local e=eligible[s.event];line('Событие '..s.event..'/'..#eligible..': '..e.kind..' | tick '..e.tick..' | seq '..e.sequence)
  line('Тела '..e.entity..' / '..e.other..' | модель '..e.model)
  line('Точка '..vector(e.point)..' | нормаль '..vector(e.normal))
  if e.material or e.other_material then
   line('Материалы: '..(e.material or '?')..' / '..(e.other_material or '?'))
  end
  if e.values.pair_rule_applied ~= nil then
   local mode=e.values.pair_rule_applied==1 and 'правило пары' or 'комбинация Jolt'
   line(mode..' | трение '..num(e.values.effective_friction)..' | упругость '..num(e.values.effective_restitution))
  end
  if e.values.energy_complete then line('Баланс полный: '..tostring(e.values.energy_complete==1));line('Причины: '..reasons(e.values.energy_limitations))end
  if e.values.impulse_estimated then line('Импульс: '..(e.values.impulse_estimated==1 and 'ОЦЕНКА Jolt' or 'измерен'))end
  for _,k in ipairs(sorted(e.values))do line(k..' = '..num(e.values[k]))end
  line('Энергия: J; напряжения: Pa; импульсы: N·s. allocation — лимит, не дополнительный расход.')
 end
 return out
end
local function choose(id)s.selected=id;s.frozen=false;s.page=0;s.event=nil;s.follow=true;s.last=nil;refresh()end
local function widget(id,kind,text,x,y,w,h)
 s.widgets[id]=true;assert(ws.widget('inspector',{id=id,kind=kind,text=text,x=x,y=y,width=w,height=h or 24}))
end
local function button(id,text,x,y,w,fn)s.actions[id]=fn;widget(id,'button',text,x,y,w,28)end
render=function()
 local window=ws.get_window('inspector');if not window then return end
 local old=s.widgets;s.widgets={};s.actions={};local W,H=window.width,window.height-32
 button('refresh','Обновить',12,8,100,function()s.event=nil;refresh()end)
 button('aim','Под прицелом',120,8,130,function()local h=nc.world.raycast(100);if h and h.entity then choose(h.entity)else s.status='Под прицелом нет физического тела.';render()end end)
 button('freeze',s.frozen and 'Продолжить' or 'Закрепить снимок',258,8,165,function()s.frozen=not s.frozen;refresh()end)
 button('export','Экспорт отчёта',431,8,155,function()
  local oldTab,oldEvent,oldFollow=s.tab,s.event,s.follow
  local report={'Physics Debug Inspector experimental v0 — bounded snapshot','Forces: pre-step sample. Energy and contact response may be estimated.'}
  for _,tab in ipairs({'body','models','joints'})do s.tab=tab;report[#report+1]='\n['..tab..']';for _,line in ipairs(lines())do report[#report+1]=line end end
  if s.data then
   s.tab='contacts';s.follow=false;report[#report+1]='\n[Last up to 12 events]'
   for i=math.max(1,#s.data.events-11),#s.data.events do s.event=i;for _,line in ipairs(lines())do report[#report+1]=line end end
  end
  s.tab,s.event,s.follow=oldTab,oldEvent,oldFollow
  local oldText,revision=nc.files.read('inspection.txt')
  local ok,err=nc.files.write('inspection.txt',table.concat(report,'\n')..'\n',oldText and revision or '')
  s.status=ok and 'Сохранено: session~/physics_inspector/inspection.txt' or tostring(err);render()
 end)
 widget('list_title','label','Тела: '..#s.bodies,12,46,210)
 for i=1,10 do local b=s.bodies[s.listPage*10+i];if b then button('body_'..i,'#'..b.entity..' '..b.prefab:sub(1,21),12,76+(i-1)*30,210,function()choose(b.entity)end)end end
 button('list_prev','<',12,384,48,function()s.listPage=math.max(0,s.listPage-1);render()end)
 button('list_next','>',170,384,48,function()s.listPage=math.min(math.max(0,math.ceil(#s.bodies/10)-1),s.listPage+1);render()end)
 local tabs={{'body','Тело'},{'models','Модели'},{'contacts','События'},{'energy','Энергия'},{'joints','Связи'}}
 for i,t in ipairs(tabs)do button('tab_'..t[1],t[2],238+(i-1)*105,46,100,function()s.tab=t[1];s.page=0;s.event=nil;s.follow=true;render()end)end
 button('event_prev','Событие <',238,82,115,function()s.follow=false;s.event=math.max(1,(s.event or 1)-1);s.page=0;render()end)
 button('event_next','Событие >',361,82,115,function()s.follow=false;s.event=(s.event or 1)+1;s.page=0;render()end)
 local text={};local columns=math.max(35,math.floor((W-265)/8))
 for _,raw in ipairs(lines())do
  local current='';for word in raw:gmatch('%S+')do
   if #current>0 and #current+#word+1>columns then text[#text+1]=current;current=word
   else current=#current>0 and current..' '..word or word end
  end;text[#text+1]=current
 end
 local rows=math.max(1,math.floor((H-180)/23));s.page=math.min(s.page,math.max(0,math.ceil(#text/rows)-1))
 for row=1,rows do widget('line_'..row,'label',text[s.page*rows+row] or ' ',238,120+(row-1)*23,W-255)end
 button('page_prev','Страница <',238,H-57,125,function()s.page=math.max(0,s.page-1);render()end)
 button('page_next','Страница >',371,H-57,125,function()s.page=s.page+1;render()end)
 widget('page','label',string.format('%d / %d',s.page+1,math.max(1,math.ceil(#text/rows))),507,H-55,120)
 widget('status','label',s.status,12,H-26,W-24)
 for id in pairs(old)do if not s.widgets[id]then ws.remove_widget('inspector',id)end end
end
refresh=function()
 if not s.frozen then
  local frame=assert(nc.physics.debug_bodies());s.bodies=frame.bodies
  s.listPage=math.min(s.listPage,math.max(0,math.ceil(#s.bodies/10)-1))
  if s.selected then s.data=assert(nc.physics.inspect(s.selected));if s.data.body then s.last=s.data end end
 end
 render()
end
assert(ws.window{id='inspector',title='Physics Debug Inspector',x=65,y=15,width=1020,height=650,min_width=820,min_height=520})
assert(ws.tool{id='physics',title='Physics Inspector',icon='textures/inspector.png',window='inspector'})
assert(nc.events.on('workspace:tool',function(e)if e.data.tool=='physics'then refresh()end end))
assert(nc.events.on('workspace:window',function(e)if e.data.window=='inspector'then render()end end))
assert(nc.events.on('workspace:widget',function(e)local d=e.data;if d.window=='inspector'and d.phase=='click'and s.actions[d.widget]then s.actions[d.widget]()end end))
refresh()
return {on_update=function(dt)s.timer=s.timer+dt;if s.timer>=.25 then s.timer=0;local w=ws.get_window('inspector');if w and w.open then refresh()end end end}
