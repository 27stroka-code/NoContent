-- Terminal is an ordinary Lua mod. The host only provides generic windows and
-- an isolated directory named after the calling mod inside the active session.
local ws, fs, scenario = nc.workspace, nc.files, nc.scenario
local state = {
    cwd = '', history = {''}, historyIndex = 1, cache = {}, expanded = {[''] = true},
    entries = {}, tree = {}, fileOffset = 0, treeOffset = 0, selected = nil,
    file = nil, revision = nil, dirty = false, external = false, status = '',
    dialog = nil, actions = {}, widgets = {},
    error = false,
}
local render, refresh, navigate, openFile, save, dialog, dismiss
local scenarioStatus = {available=false, phase="idle", diagnostic="", running_file="", file=""}
local function join(a,b) return a == '' and b or a..'/'..b end
local function parent(p) return p:match('^(.*)/[^/]+$') or '' end
local function filename(p) return p:match('[^/]+$') or p end
local function safeLabel(s)
    s=s:gsub('[%c]','?');if not utf8.len(s) then s=s:gsub('[\128-\255]','?') end;local finish=math.min(#s,220)
    while finish<#s and finish>0 do local nextByte=s:byte(finish+1);if nextByte<128 or nextByte>=192 then break end;finish=finish-1 end
    return s:sub(1,finish)
end
local errors = {
    no_active_session='Open a saved game session to use Terminal.',
    invalid_path='Invalid name or path. Use a relative name without .., slashes or reserved characters.',
    already_exists='This name already exists.', links_forbidden='Links are blocked inside this workspace.',
    regular_unlinked_file_required='Only regular files without links can be opened.',
    file_unavailable_or_link='File is unavailable or is a link. Refresh the folder.',
    directory_unavailable='Directory is unavailable. Refresh or go back.',
    directory_unavailable_or_link='Directory is unavailable or is a link.',
    text_size_limit='The editor supports UTF-8 text up to 128 KiB.',
    not_utf8_text='This file is not UTF-8 text. Binary files cannot be edited.',
    file_changed_externally='File changed outside Terminal. Reload it before saving.',
    directory_entry_limit='This directory has more than 1024 entries.',
    file_operation_budget='Too many file operations this frame. Please retry.',
}
local function fail(err) state.error=true;state.status=errors[err] or ('File operation failed: '..tostring(err)); return false end
local function list(path)
    if state.cache[path] then return state.cache[path] end
    local items,err=fs.list(path)
    if not items then fail(err); return nil end
    state.cache[path]=items; return items
end
local function bodyText() local w=ws.get_widget('files','source'); return w and w.text or '' end
local function put(id,kind,text,x,y,w,h,selected,enabled,tone,style)
    local widget={id=id,kind=kind,text=text or '',x=x,y=y,width=w,height=h,selected=selected,enabled=enabled~=false,tone=tone}
    for key,value in pairs(style or {}) do widget[key]=value end
    state.widgets[id]=widget
    local old=state.previousWidgets[id]
    if old and id~='source' then
        local same=true
        for key,value in pairs(widget) do if old[key]~=value then same=false;break end end
        if same then for key in pairs(old) do if widget[key]==nil then same=false;break end end end
        if same then return end
    end
    assert(ws.widget('files',widget))
end
local function message(text) state.status=text;state.error=false end
local function buildTree()
    local out={{path='',depth=0,title='terminal',kind='directory'}}
    local function visit(path,depth)
        if not state.expanded[path] or depth>=12 or #out>=96 then return end
        local items=state.cache[path] -- Listings are loaded on navigation/expansion, never invented.
        if not items then return end
        for _,entry in ipairs(items) do
            if entry.kind=='directory' and #out<96 then
                local child=join(path,entry.name)
                out[#out+1]={path=child,depth=depth+1,title=entry.name,kind='directory'}
                visit(child,depth+1)
            end
        end
    end
    visit('',0);state.tree=out
end
local function discardThen(action)
    if not state.dirty then action();return end
    dialog('Unsaved changes','Save changes to '..safeLabel(filename(state.file))..'?',nil,{
        {'Save',function() if save() then action() end end},
        {'Discard',function() state.dirty=false;action() end},
    })
end
dialog=function(title,text,initial,options)
    state.dialog={options=options,hasInput=initial~=nil}
    local main=ws.get_window('files')
    assert(ws.window{id='dialog',title=title,x=main.x+36,y=main.y+96,width=math.min(570,main.width-36),height=190,min_width=300,min_height=190})
    assert(ws.widget('dialog',{id='message',text=text:sub(1,500),x=12,y=8,width=530,height=42}))
    if initial~=nil then assert(ws.widget('dialog',{id='name',kind='input',text=initial,x=12,y=54,width=510,height=28}))
    else ws.remove_widget('dialog','name') end
    for i=1,3 do ws.remove_widget('dialog','choice'..i) end
    for i,choice in ipairs(options) do assert(ws.widget('dialog',{id='choice'..i,kind='button',text=choice[1],x=12+(i-1)*116,y=108,width=108,height=28})) end
    assert(ws.widget('dialog',{id='cancel',kind='button',text='Cancel',x=12+#options*116,y=108,width=100,height=28}))
    assert(ws.open('dialog'))
end
dismiss=function() state.dialog=nil;ws.close('dialog') end
save=function()
    if not state.file then message('Choose or create a text file first.');return false end
    local rev,err=fs.write(state.file,bodyText(),state.revision)
    if not rev then fail(err);state.external=err=='file_changed_externally';render();return false end
    state.revision=rev;state.dirty=false;state.external=false
    state.cache[parent(state.file)]=nil;state.entries=list(state.cwd) or state.entries
    message('Saved '..safeLabel(state.file));render();return true
end
openFile=function(path)
    discardThen(function()
        local text,rev=fs.read(path)
        if not text then fail(rev);render();return end
        state.file=path;state.revision=rev;state.dirty=false;state.external=false;state.source=text
        message('Opened '..safeLabel(path));render();state.source=nil
    end)
end
local function reload()
    if not state.file then return end
    discardThen(function() local p=state.file;state.dirty=false;openFile(p) end)
end
navigate=function(path,history)
    local items=list(path);if not items then render();return end
    state.cwd=path;state.entries=items;state.selected=nil;state.fileOffset=0
    local p=path
    while true do state.expanded[p]=true;if not state.cache[p] then list(p) end;if p=='' then break end;p=parent(p) end
    if history~=false and state.history[state.historyIndex]~=path then
        for i=#state.history,state.historyIndex+1,-1 do state.history[i]=nil end
        state.history[#state.history+1]=path;state.historyIndex=#state.history
    end
    message(#items..' items');render()
end
refresh=function()
    local old=state.cache;state.cache={}
    -- Refresh visible/previously expanded directory data within the native API budget.
    local items=list(state.cwd)
    if not items then state.cache=old;render();return end
    state.entries=items
    local n=1
    for p in pairs(old) do if p~=state.cwd and state.expanded[p] and n<10 then list(p);n=n+1 end end
    if state.file then
        local text,rev=fs.read(state.file)
        if text then
            state.external=rev~=state.revision
            if not state.dirty then state.source=text;state.revision=rev;state.external=false end
        else state.external=true end
    end
    if state.selected then local exists=false;for _,e in ipairs(items) do if e.name==state.selected.name then state.selected=e;exists=true;break end end;if not exists then state.selected=nil end end
    message(state.external and 'External changes detected. Reload the editor before saving.' or 'Refreshed from disk.');render();state.source=nil
end
local sample = [[#include "nc_scenario.h"

extern "C" void nc_fixed_update(double dt) {
    using nc::Axis;
    static nc::Handle cube;
    static double x, y, z, elapsed;
    if (!cube || !nc::exists(cube)) {
        x = nc::player(Axis::x);
        y = nc::player(Axis::y) + 1.1;
        z = nc::player(Axis::z) - 3.0;
        cube = nc::spawn("terminal.scenario_cube", x, y, z);
        nc::color(cube, 0.18, 0.72, 1.0);
        return;
    }
    elapsed += dt;
    if (elapsed >= 4.0) elapsed -= 4.0;
    const double k = elapsed < 2.0 ? elapsed / 2.0 : (4.0 - elapsed) / 2.0;
    nc::move(cube, x + 2.0 * k * k * (3.0 - 2.0 * k) - 1.0, y, z);
    nc::velocity(cube, 0.0, 0.0, 0.0);
}
]]

local function runScenario()
    if not state.file or not scenario then return end
    for line in (bodyText()..'\n'):gmatch('([^\n]*)\n') do
        if line:match('^%s*%+entity%s*$') then
            state.error=true;state.status='Remove +entity before running the scenario.';render();return
        end
    end
    if state.dirty and not save() then return end
    local ok, err = scenario.start(state.file)
    if not ok then fail(err);render();return end
    scenarioStatus=scenario.status()
    render()
end

local function stopScenario()
    if not scenario then return end
    scenario.stop()
    scenarioStatus=scenario.status()
    ws.close('scenario_log')
    render()
end

local function showScenarioLog()
    local main=ws.get_window('files')
    assert(ws.window{id='scenario_log',title='C++ diagnostics',x=main.x+36,y=main.y+72,
        width=math.min(720,main.width-36),height=310,min_width=320,min_height=140})
    assert(ws.open('scenario_log'))
end

local function renderScenarioLog()
    local win=ws.get_window('scenario_log')
    if not win or not win.open then return end
    local text=scenarioStatus.diagnostic:gsub('\r\n','\n'):gsub('\r','\n'):gsub('[%z\1-\8\11\12\14-\31]', '?')
    if not utf8.len(text) then text=text:gsub('[\128-\255]','?') end
    assert(ws.widget('scenario_log',{id='log',kind='editor',text=text,
        x=12,y=8,width=win.width-24,height=win.height-52,enabled=false}))
end

local function newEntry(isDirectory)
    local function create(name, source)
            if name=='' or name:find('[/\\]') then fail('invalid_path');render();return end
            local path=join(state.cwd,name)
            local ok,err
            if isDirectory then ok,err=fs.mkdir(path) else ok,err=fs.write(path,source,'') end
            if not ok then fail(err);render();return end
            state.cache[state.cwd]=nil;navigate(state.cwd,false)
            if not isDirectory then openFile(path) end
    end
    local actions={{'Create',function(name) create(name,'') end}}
    if not isDirectory and scenarioStatus.available then
        actions[#actions+1]={'Example',function(name) create(name,sample) end}
        actions[#actions+1]={'Music demo',function(name)
            local source,err=scenario.example('megalovania')
            if not source then fail(err);render();return end
            create(name=='scenario.cpp' and 'megalovania.cpp' or name,source)
        end}
    end
    dialog(isDirectory and 'New directory' or 'New C++ source',
        'Create in session~/terminal'..(state.cwd=='' and '' or '/'..safeLabel(state.cwd)),
        isDirectory and '' or 'scenario.cpp',actions)
end
local function renameEntry()
    local e=state.selected;if not e then return end
    dialog('Rename',safeLabel(e.name),e.name,{{'Rename',function(name)
        if name=='' or name:find('[/\\]') then fail('invalid_path');render();return end
        local old,new=join(state.cwd,e.name),join(state.cwd,name)
        local ok,err=fs.rename(old,new);if not ok then fail(err);render();return end
        if state.file==old or (state.file and state.file:sub(1,#old+1)==old..'/') then state.file=new..state.file:sub(#old+1) end
        state.cache={};state.expanded={['']=true};navigate(state.cwd,false);message('Renamed on disk.');render()
    end}})
end
local function deleteEntry()
    local e=state.selected;if not e then return end
    local path=join(state.cwd,e.name)
    dialog('Delete from disk',e.kind=='directory' and ('Delete directory and ALL its contents: '..safeLabel(e.name)..'?') or ('Permanently delete '..safeLabel(e.name)..'?'),nil,{{'Delete',function()
        local ok,err=fs.remove(path);if not ok then fail(err);render();return end
        if state.file==path or (state.file and state.file:sub(1,#path+1)==path..'/') then state.file=nil;state.revision=nil;state.dirty=false;state.external=false;state.source='' end
        state.cache={};state.expanded={['']=true};navigate(state.cwd,false);state.source=nil;message('Deleted from disk.');render()
    end}})
end
local function openSelected()
    local e=state.selected
    if not e then return end
    if e.kind=='directory' then navigate(join(state.cwd,e.name))
    elseif e.kind=='file' then openFile(join(state.cwd,e.name)) end
end

-- Geometry is in the Q-Workspace.svg canvas units. Only the centre
-- columns and the space between fixed toolbars grow when the window resizes.
local colors={panel=0x1e232e,field=0x131823,button=0x2e384a,blue=0x293b4f,
    accent=0x2b576e,danger=0x4c3040,heading=0xadd1e8,muted=0x9cadc4,
    active=0xebf2fa,disabled=0x828fa3}

local function stateLabelFor(runtime)
    local running=runtime.running_file~=''
    if not runtime.available then return 'C++ runtime unavailable in this build' end
    if runtime.phase=='building' then return 'Building '..filename(runtime.file)..(running and '  •  previous version is running' or '…') end
    if runtime.phase=='error' then return running and 'Apply failed  •  previous version is running' or 'C++ scenario failed' end
    if running then return 'Running  •  '..filename(runtime.running_file) end
    return 'C++ ready  •  Run a saved .cpp file'
end

render=function()
    local geometry=ws.get_window('files')
    local dw,dh=geometry.width-874,geometry.height-514
    local treeY=219.88+math.floor(dh*.5)
    state.treeY,state.fileTop=treeY,53
    state.fileBottom=treeY-15
    local fileRows=math.max(1,math.floor((state.fileBottom-53)/20))
    local treeRows=math.max(1,math.floor((411+dh-(treeY+23))/23))
    local old=state.widgets
    state.previousWidgets=old
    state.widgets,state.actions={},{}

    local function panel(id,x,y,w,h,color,radius)
        put(id,'panel','',x,y,w,h,nil,nil,nil,{background=color or colors.panel,radius=radius or 6})
    end
    local function label(id,value,x,y,w,font,color,uiFont)
        put(id,'label',value,x,y,w,22,nil,nil,nil,
            {foreground=color or colors.muted,font_size=font,text_x=0,text_y=0,ui_font=uiFont})
    end
    local function control(id,text,x,y,w,h,action,enabled,background,radius,font,padX,padY,alpha,selected)
        state.actions[id]=action
        put(id,'button',text,x,y,w,h,selected,enabled,nil,
            {background=background or colors.button,radius=radius or 5,font_size=font or 15,
            text_x=padX or 8,text_y=padY or 3,opacity=alpha or 1,
            foreground=enabled==false and colors.disabled or colors.active})
    end
    panel('navigation',5.46,.71,770.02+dw,27.24,0x08101c,3.39)
    control('back','‹',10.22,4.94,19,18.77,function()
        local i=state.historyIndex-1
        if i>=1 then local p=state.history[i];if list(p) then state.historyIndex=i;navigate(p,false) end end
    end,state.historyIndex>1,nil,3.39,10.06,7,2,.42)
    control('forward','›',31.94,4.94,19,18.77,function()
        local i=state.historyIndex+1
        if i<=#state.history then local p=state.history[i];if list(p) then state.historyIndex=i;navigate(p,false) end end
    end,state.historyIndex<#state.history,nil,3.39,10.06,8,2,.42)
    control('up','↑',53.65,4.94,19,18.77,function() navigate(parent(state.cwd)) end,
        state.cwd~='',nil,3.39,8,7,2,.42)
    label('path','session~/terminal'..(state.cwd=='' and '' or '/'..safeLabel(state.cwd)),79.69,3,689+dw,15,colors.heading)
    control('refresh','Refresh',781.52+dw,2.22,78,24.70,refresh,true,colors.blue,5,15.6,14,1,.24)
    control('newfile','New C++',9.52,416.22+dh,65.10,22.57,function() discardThen(function() newEntry(false) end) end,
        true,colors.accent,4.17,11.05,8,3)
    control('mkdir','New folder',84.57,416.22+dh,70.17,22.57,function() newEntry(true) end,true,nil,4.17,12.16,9,3)
    local selected=state.selected~=nil and state.selected.kind~='blocked'
    control('open','Open',170.76,41.05,58,28,openSelected,selected,nil,5,15,8,3,.42)
    control('rename','Rename',233.76,41.05,74,28,renameEntry,selected,nil,5,15,8,3,.42)
    control('delete','Delete',312.76,41.05,64,28,deleteEntry,selected,colors.danger,5,15,8,3,.42)
    control('reload','Reload',609.16+dw,42.12,72,28,reload,state.file~=nil,nil,5,15,8,3,.42)
    control('save','Save',687.16+dw,42.12,66,28,save,state.file~=nil,colors.accent,5,15,8,3,.42)

    panel('files_panel',11.44,33.35,145.09,treeY-40,nil,3.80)
    panel('tree_panel',10.18,treeY,144.97,412.14+dh-treeY,nil,4.59)
    panel('editor_panel',170.29,82.87,583.60+dw,274.25+dh)
    label('list_title','Files',20.56,36.9,130,11.07,colors.heading)
    label('tree_title','Filesystem',19.65,treeY+4.2,130,12.08,colors.heading)
    local title='C++ Editor'..(state.file and ('  /  '..safeLabel(filename(state.file))) or '')
    if state.dirty then title=title..' *' end
    if state.external then title=title..'  •  Changed on disk' end
    label('file_title',title,177.51,85.4,570+dw,15.06,colors.heading)
    buildTree()
    state.treeOffset=math.max(0,math.min(state.treeOffset,math.max(0,#state.tree-treeRows)))
    for row=1,treeRows do
        local t=state.tree[row+state.treeOffset]
        if t then
            local y=treeY+21.6+(row-1)*23
            local indent=math.min(4,t.depth)*8
            control('branch'..row,state.expanded[t.path] and '−' or '+',13.33+indent,y,20.53,19.49,function()
                state.expanded[t.path]=not state.expanded[t.path]
                if state.expanded[t.path] then list(t.path) end
                render()
            end,true,colors.blue,3.95,12.08,6,1,.24)
            local current=state.cwd==t.path
            control('tree'..row,safeLabel(t.title),34.66+indent,y+2.19,95.55-indent,22.55,
                function() navigate(t.path) end,true,current and 0x3b536c or colors.blue,3.95,12.08,7,1,current and .848 or .24)
        end
    end
    state.fileOffset=math.max(0,math.min(state.fileOffset,math.max(0,#state.entries-fileRows)))
    for row=1,fileRows do
        local e=state.entries[row+state.fileOffset]
        if e then
            local current=(state.selected and state.selected.name==e.name) or
                (not state.selected and state.file==join(state.cwd,e.name))
            control('entry'..row,(e.kind=='directory' and '▸ ' or e.kind=='blocked' and '! ' or '')..
                safeLabel(e.name)..(e.kind=='file' and '   '..e.size..' B' or ''),15,53+(row-1)*20,138,19,function()
                    local previous=state.selected;state.selected=e
                    if e.kind=='directory' then
                        if previous and previous.name==e.name then openSelected()
                        else message('Folder selected. Choose Open or click again.');render() end
                    elseif e.kind=='file' then openSelected()
                    else message('Links and unsupported names are blocked.');render() end
                end,true,current and 0x3b536c or colors.panel,3.8,11,5,1)
        end
    end
    if #state.entries==0 then label('empty','Empty folder',20.56,51.4,127,10.16) end
    label('item_count',tostring(#state.entries)..(#state.entries==1 and ' item' or ' items'),
        13.96,treeY-20,137,9)
    put('source','editor',state.source or bodyText(),175.10,109.44,573.97+dw,224.24+dh,
        false,state.file~=nil,nil,{background=colors.field,foreground=colors.active,radius=6.02})
    if not state.file then label('empty_editor','Open or create a C++ source file.',187.19,120,555+dw,10.16) end
    put('minimap','minimap','',762.62+dw,117.13,99.04,362.87+dh,nil,nil,nil,
        {target='source',background=0x0e1119,radius=6.02})
    local runtime=scenarioStatus
    local running=runtime.running_file~=''
    if runtime.available then
        local canRun=state.file and state.file:sub(-4)=='.cpp' and runtime.phase~='building'
        control('run',running and 'Apply' or 'Run',649.58+dw,334.55+dh,46.69,21.05,
            runScenario,canRun==true,colors.accent,4.86,12.41,9,1,.42)
        control('stop','Stop',701.13+dw,334.55+dh,47.66,21.05,stopScenario,
            running or runtime.phase=='building',colors.danger,4.86,11.28,10,1,.42)
    end
    local stateText=state.file and (state.dirty and 'Unsaved  •  Ctrl+S' or 'Saved  •  Ctrl+S') or 'Ctrl+S saves the current file'
    label('editor_help',stateText,180.83,337+dh,450+dw,12.39)
    local outputY=369.12+dh
    local outputHeight=480+dh-outputY
    panel('output_panel',171.69,outputY,582.68+dw,outputHeight)
    label('output_title','output',176.59,outputY,115,10.77,colors.muted,true)
    local output=runtime.diagnostic:gsub('\r\n','\n'):gsub('\r','\n'):gsub('[%z\1-\8\11\12\14-\31]', '?')
    if #output>32768 or not utf8.len(output) then output='Open Diagnostics to view the full scenario report.' end
    put('output','editor',output,176.65,outputY+17.34,573.02+dw,outputHeight-17.34,false,false,nil,
        {background=colors.field,foreground=colors.muted,radius=6.13,font_size=11})
    label('status',safeLabel(state.status),17.54,439+dh,148,13.86,state.error and 0xffb3ab or nil)
    label('runtime_status',safeLabel(stateLabelFor(runtime)),16.92,456+dh,147,9.64,
        runtime.phase=='error' and 0xffb3ab or nil)
    if runtime.diagnostic~='' then
        control('runtime_log','Diagnostics',644+dw,outputY+.44,104,16,showScenarioLog,true,colors.blue,3,10,8,0,1)
    end
    for id in pairs(old) do if not state.widgets[id] then ws.remove_widget('files',id) end end
end
assert(ws.window{id='files',title='Terminal',x=66,y=24,width=874,height=514,min_width=660,min_height=390})
assert(ws.tool{id='terminal',title='Terminal',icon='textures/terminal.png',window='files'})
assert(nc.events.on('workspace:tool',function(e) if e.data.tool=='terminal' then refresh() end end))
assert(nc.events.on('workspace:window',function(e)
    local d=e.data
    if d.window=='files' and (d.phase=='resize' or d.phase=='open') then render() end
    if d.window=='files' and d.phase=='close' then ws.close('file_menu') end
    if d.window=='dialog' and d.phase=='close' then state.dialog=nil end
    if d.window=='scenario_log' and (d.phase=='resize' or d.phase=='open') then renderScenarioLog() end
end))
assert(nc.events.on('workspace:widget',function(e)
    local d=e.data
    if d.window=='dialog' and d.phase=='click' then
        if d.widget=='cancel' then dismiss();return end
        local i=tonumber(d.widget:match('^choice(%d+)$'));local choice=i and state.dialog and state.dialog.options[i]
        if choice then local field=state.dialog.hasInput and ws.get_widget('dialog','name');local value=field and field.text or '';dismiss();choice[2](value) end
    elseif d.window=='files' then
        if d.widget=='source' and d.phase=='change' then if not state.dirty then state.dirty=true;render() end
        elseif d.widget=='source' and d.phase=='entity_unavailable' then message('Face open space to place Terminal.');render()
        elseif d.phase=='click' then
            ws.close('file_menu')
            if state.dialog then ws.open('dialog');return end
            local action=state.actions[d.widget];if action then action() end
        end
    elseif d.window=='file_menu' and d.phase=='click' then
        ws.close('file_menu')
        if d.widget=='open' then openSelected()
        elseif d.widget=='rename' then renameEntry()
        elseif d.widget=='delete' then deleteEntry() end
    end
end))
assert(nc.events.on('workspace:pointer',function(e)
    local d=e.data
    if d.window~='files' or state.dialog then return end
    if d.phase=='down' and d.button==1 then
        if d.x>=11 and d.x<157 and d.y>=state.fileTop and d.y<state.fileBottom then
            local row=math.floor((d.y-state.fileTop)/20)+1
            local entry=state.entries[state.fileOffset+row]
            if not entry or entry.kind=='blocked' then return end
            state.selected=entry
            render()
            local main=ws.get_window('files')
            assert(ws.window{id='file_menu',title='File actions',x=main.x+d.x,y=main.y+32+d.y,width=166,height=132,min_width=160,min_height=125})
            for i,item in ipairs({{'open','Open'},{'rename','Rename'},{'delete','Delete'}}) do
                assert(ws.widget('file_menu',{id=item[1],text=item[2],kind='button',tone=i==3 and 'danger' or 'quiet',x=7,y=4+(i-1)*30,width=151,height=28}))
            end
            assert(ws.open('file_menu'))
        end
    elseif d.phase=='scroll' then
        local amount=math.floor(-(d.scroll_y or 0)*3)
        if d.x>=10 and d.x<157 and d.y>=state.treeY then state.treeOffset=state.treeOffset+amount
        elseif d.x>=10 and d.x<157 and d.y>=33 then state.fileOffset=state.fileOffset+amount
        else return end
        render()
    end
end))
assert(nc.events.on('workspace:mode',function(e) if not e.data.active then ws.close('file_menu') end end))
assert(nc.events.on('workspace:key',function(e)
    local d=e.data;if not d.down or d.window~='files' or state.dialog then return end
    if d.key==83 and (math.floor(d.modifiers/2)%2)==1 then save() elseif d.key==294 then refresh() end
end))
local initial,err=fs.list('')
if initial then state.cache['']=initial;state.entries=initial;message('Choose a folder or create a C++ source file.') else fail(err) end
if scenario then scenarioStatus=scenario.status() or scenarioStatus end
render()
local poll=0
return {
    on_fixed_update=function(dt)
        if not scenario or not scenarioStatus.available then return end
        poll=poll+dt
        if poll<.15 then return end
        poll=0
        local nextStatus=scenario.status()
        if nextStatus and (nextStatus.phase~=scenarioStatus.phase or
            nextStatus.diagnostic~=scenarioStatus.diagnostic or nextStatus.running_file~=scenarioStatus.running_file) then
            scenarioStatus=nextStatus
            render()
            renderScenarioLog()
        end
    end
}
