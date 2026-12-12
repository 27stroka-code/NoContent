-- Ordinary mod: all windows, light ownership and session I/O use public APIs.
local ws, light = nc.workspace, nc.lighting
local s={list={},page=0,selected=nil,status='Создайте лампу или выберите сохранённую.',actions={},widgets={},undo=nil,dirty=false,timer=0,confirm=nil}
local render,refresh,select,apply
local numeric={'x','y','z','r','g','b','intensity','range','priority'}
local captions={x='X, м',y='Y, м',z='Z, м',r='Красный, linear',g='Зелёный, linear',b='Синий, linear',intensity='Сила света',range='Дальность, м',priority='Приоритет 0–3'}
local function copy(t) local out={};for k,v in pairs(t)do out[k]=v end;return out end
local function message(text) s.status=text end
local function fail(err) message('Ошибка: '..tostring(err));render();return false end
local function current() return s.selected and light.get(s.selected) end
local function widget(id,kind,text,x,y,w,h,enabled,selected)
    s.widgets[id]=true
    assert(ws.widget('lights',{id=id,kind=kind,text=text,x=x,y=y,width=w,height=h or 28,enabled=enabled~=false,selected=selected or false}))
end
local function label(id,text,x,y,w)widget(id,'label',text,x,y,w,24)end
local function button(id,text,x,y,w,action,enabled,chosen)
    s.actions[id]=action;widget(id,'button',text,x,y,w,28,enabled,chosen)
end
local function inputs()
    local patch={experimental_version=0}
    for _,name in ipairs(numeric)do
        local w=ws.get_widget('lights','field_'..name)
        local n=w and tonumber(w.text)
        if not n or n~=n or math.abs(n)==math.huge then message('Неверное число: '..captions[name]);return nil end
        patch[name]=n
    end
    return patch
end
local function edit(patch)
    local old=current();if not old then return fail('Выберите лампу') end
    patch.experimental_version=0
    local ok,err=light.patch(s.selected,patch)
    if not ok then return fail(err) end
    s.undo={handle=copy(s.selected),properties=old.properties};s.dirty=false
    message('Изменения применены.');render();return true
end
apply=function()local p=inputs();if p then return edit(p) else render();return false end end
select=function(entry)
    if s.dirty then message('Сначала примените или сбросьте изменённые поля.');render();return end
    s.selected=copy(entry);s.confirm=nil;message('Выбрана '..entry.name);render()
end
refresh=function()
    local list,err=light.list();if not list then return fail(err) end;s.list=list
    s.page=math.max(0,math.min(s.page,math.floor(math.max(0,#list-1)/8)))
    if s.selected and not current() then s.selected=nil;s.dirty=false end
    render()
end
local function newLamp(clone)
    if s.dirty then message('Примените или сбросьте поля перед созданием.');render();return end
    local p
    if clone and current()then p=copy(current().properties);p.entity=0;p.x=current().world_x+.5;p.y=current().world_y;p.z=current().world_z
    else
        local player=nc.player.get_state();if not player then return fail('Игрок недоступен')end
        p={experimental_version=0,units='legacy',kind='point',x=player.eye.x+player.direction.x*2,y=player.eye.y+player.direction.y*2,z=player.eye.z+player.direction.z*2,r=1,g=.92,b=.8,intensity=120,range=12,priority=1,enabled=true,shadows=true,gi=true,persistent=true}
    end
    local used={};for _,v in ipairs(light.list())do used[v.name]=true end
    local n=1;while used['lamp_'..n]do n=n+1 end
    local h,err=light.create('lamp_'..n,p);if not h then return fail(err) end
    s.selected=h;s.undo=nil;s.confirm=nil;message('Лампа создана; сохраняется вместе с сессией.');refresh()
end
local function export()
    s.export={list=light.list(),index=1,lines={'-- NoContent Lighting API experimental v0. Copy into the destination mod.','-- Call the returned function with nc.lighting; handles are never serialized.','return function(lighting)'}}
    message('Экспорт подготавливается…');render()
end
local function exportStep()
    local job=s.export;if not job then return end;local lines=job.lines
    for _=1,8 do
        local entry=job.list[job.index];if not entry then break end;job.index=job.index+1
        local st=light.get(entry);if not st then s.export=nil;return fail('Список ламп изменился; повторите экспорт')end;local p=st.properties
        -- Entity IDs belong to this session/mod; export a standalone world-space lamp.
        p=copy(p);p.entity=0;p.x=st.world_x;p.y=st.world_y;p.z=st.world_z
        lines[#lines+1]='  assert(lighting.create('..string.format('%q',entry.name)..', {'
        for _,key in ipairs({'experimental_version','units','kind','color_space','x','y','z','r','g','b','intensity','range','priority','enabled','shadows','gi','persistent','entity'})do
            local v=p[key];local text=type(v)=='string' and string.format('%q',v) or type(v)=='number' and string.format('%.9g',v) or tostring(v)
            lines[#lines+1]='    '..key..' = '..text..','
        end
        lines[#lines+1]='  }))'
    end
    if job.index<=#job.list then return end
    lines[#lines+1]='end';lines[#lines+1]=''
    local text,revision=nc.files.read('lighting.lua')
    local ok,err=nc.files.write('lighting.lua',table.concat(lines,'\n'),text and revision or '')
    s.export=nil
    if not ok then return fail(err)end
    message('Экспорт: session~/lighting_tools/lighting.lua');render()
end
render=function()
    local w=ws.get_window('lights');if not w then return end
    local W,H=w.width,w.height-32;local old=s.widgets;s.widgets={};s.actions={}
    local st=current();local enabled=st~=nil;local x=232;local right=W-x-18
    label('title','Lighting Tools · experimental v0',12,8,W-30)
    button('create','+ Лампа',12,38,100,function()newLamp(false)end)
    button('refresh','Обновить',120,38,100,refresh)
    for row=1,8 do local item=s.list[s.page*8+row]
        if item then button('lamp_'..row,item.name,12,74+(row-1)*30,208,function()select(item)end,true,s.selected and s.selected.id==item.id)end
    end
    button('previous','<',12,322,42,function()s.page=math.max(0,s.page-1);render()end,s.page>0)
    label('page',string.format('%d / %d',s.page+1,math.max(1,math.ceil(#s.list/8))),66,324,100)
    button('next','>',178,322,42,function()s.page=s.page+1;render()end,(s.page+1)*8<#s.list)
    button('clone','Копия',12,360,100,function()newLamp(true)end,enabled)
    button('remove',s.confirm and 'Подтвердить' or 'Удалить',120,360,100,function()
        if not s.confirm then s.confirm=s.selected.id;message('Удалить лампу? Нажмите «Подтвердить».');render();return end
        local ok,err=light.remove(s.selected);if not ok then return fail(err)end
        s.selected=nil;s.confirm=nil;s.dirty=false;s.undo=nil;message('Лампа удалена.');refresh()
    end,enabled)
    button('export','Экспорт Lua',12,398,208,export,#s.list>0)
    label('selected',st and st.name..(s.dirty and ' *' or '') or 'Выберите лампу',x,40,right)
    for index,name in ipairs(numeric)do
        local col=(index-1)%3;local row=math.floor((index-1)/3);local cell=math.floor(right/3);local cx=x+col*cell;local cy=70+row*56
        label('label_'..name,st and captions[name]:gsub(', linear',', '..st.properties.color_space) or captions[name],cx,cy,cell-8)
        local previous=ws.get_widget('lights','field_'..name)
        local text=s.dirty and previous and previous.text or st and string.format('%.6g',st.properties[name]) or ''
        widget('field_'..name,'input',text,cx,cy+24,cell-10,28,enabled)
    end
    button('apply','Применить',x,246,120,apply,enabled)
    button('revert','Сброс полей',x+128,246,125,function()s.dirty=false;message('Поля восстановлены.');render()end,enabled)
    button('undo','Отменить',x+261,246,120,function()
        local undo=s.undo;if not undo then return end
        local ok,err=light.update(undo.handle,undo.properties);if not ok then return fail(err)end
        s.undo=nil;s.dirty=false;message('Последнее изменение отменено.');render()
    end,s.undo~=nil)
    if st then
        for i,key in ipairs({'enabled','shadows','gi','persistent'})do
            local names={enabled='Включён',shadows='Тени',gi='GI',persistent='Сохранять'}
            button('toggle_'..key,names[key]..': '..(st.properties[key] and 'да' or 'нет'),x+(i-1)*math.floor(right/4),284,math.floor(right/4)-6,function()if s.dirty and not apply()then return end;local v=current();if v then edit({[key]=not v.properties[key]})end end,true,st.properties[key])
        end
    end
    button('place','К прицелу',x,322,120,function()
        local hit=nc.world.raycast(12);if not hit or not hit.hit then return fail('Нет поверхности перед игроком')end
        edit({entity=0,x=hit.position.x+hit.normal.x*.2,y=hit.position.y+hit.normal.y*.2,z=hit.position.z+hit.normal.z*.2})
    end,enabled)
    button('units',st and ('Единицы: '..st.properties.units) or 'Единицы',x+128,322,140,function()if st then edit({units=st.properties.units=='cd' and 'legacy' or 'cd'})end end,enabled)
    button('detach','Отвязать',x+276,322,110,function()edit({entity=0,x=st.world_x,y=st.world_y,z=st.world_z})end,enabled and st.properties.entity~=0)
    label('unit_help','cd требует HDR карты; смена единиц сохраняет число.',x,356,right)
    local c=light.capabilities() or {registered=0,max_lights=4096,direct_budget=0,shadow_budget=0,gi_budget=0}
    local profile=light.get_profile() or {authority='',hdr_active=false}
    label('budgets',string.format('Лампы %d / %d · direct %d · shadows %d · GI %d',c.registered,c.max_lights,c.direct_budget,c.shadow_budget,c.gi_budget),x,382,right)
    label('profile','Профиль: '..(profile.authority~='' and profile.authority or 'базовый')..' · HDR '..(profile.hdr_active and 'активен' or 'выключен'),x,406,right)
    label('allocation',st and ('direct: '..st.direct_reason..' · shadow: '..st.shadow_reason..' · GI: '..st.gi_reason) or 'Изменения применяются кнопкой; GI накапливается асинхронно.',x,430,right)
    label('status',s.status:sub(1,460),12,H-32,W-28)
    for id in pairs(old)do if not s.widgets[id]then ws.remove_widget('lights',id)end end
end
assert(ws.window{id='lights',title='Lighting Tools',x=50,y=10,width=900,height=520,min_width=850,min_height=520})
assert(ws.tool{id='lighting',title='Lighting Tools',icon='textures/light.png',window='lights'})
assert(nc.events.on('workspace:tool',function(e)if e.data.tool=='lighting'then refresh()end end))
assert(nc.events.on('workspace:window',function(e)if e.data.window=='lights'and(e.data.phase=='resize'or e.data.phase=='open')then render()end end))
assert(nc.events.on('workspace:widget',function(e)
    local d=e.data;if d.window~='lights'then return end
    if d.phase=='change'and d.widget:match('^field_')then s.dirty=true
    elseif d.phase=='click'then local action=s.actions[d.widget];if action then action()end end
end))
assert(nc.events.on('workspace:key',function(e)if e.data.window=='lights'and e.data.down and e.data.key==257 then apply()end end))
refresh()
return {on_update=function(dt)
    exportStep()
    s.timer=s.timer+dt;if s.timer<1 then return end;s.timer=0
    local w=ws.get_window('lights');if w and w.open and not s.dirty then render()end
end}
