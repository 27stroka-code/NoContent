-- Doriax 0.8.5 native Lua. Attach to one trusted UI scene.
local Editor = { name = "Doriax Interface Editor" }
Editor.__index = Editor

local defaults = {
    {"PlayButton", "button"}, {"SettingsButton", "button"}, {"TitleText", "text"}
}
local constructors = { button = Button, text = Text, image = Image, panel = Panel }
local MAX_TARGETS, MAX_HISTORY = 12, 32

local function number(value, min, max)
    local n = tonumber(value)
    return n and n >= min and n <= max and n or nil
end

local function rgba(hex)
    hex = hex:match("^%s*#?([%da-fA-F]+)%s*$")
    if not hex or (#hex ~= 6 and #hex ~= 8) then return end
    return Vector4(tonumber(hex:sub(1,2),16)/255, tonumber(hex:sub(3,4),16)/255,
        tonumber(hex:sub(5,6),16)/255, #hex == 8 and tonumber(hex:sub(7,8),16)/255 or 1)
end

local function colorHex(c)
    local function byte(n) return math.floor(math.max(0, math.min(1, n))*255+.5) end
    return ("#%02X%02X%02X%02X"):format(byte(c.x),byte(c.y),byte(c.z),byte(c.w))
end

local function snapshot(item)
    local o = item.object
    local p = o.position
    return {x=p.x, y=p.y, w=o.width, h=o.height,
        color=colorHex(item.kind=="button" and o.colorNormal or o.color),
        text=item.kind=="button" and o.label or item.kind=="text" and o.text or nil}
end

local function apply(item, state)
    local o = item.object
    o:setPosition(state.x, state.y, o.position.z)
    if item.kind~="text" then o:setSize(state.w, state.h)
    else o:setSize(o.fixedWidth and state.w or o.width, o.fixedHeight and state.h or o.height) end
    if item.kind == "button" then
        o.colorNormal = rgba(state.color)
        o.label = state.text
    else
        o.color = rgba(state.color)
        if item.kind == "text" then o.text = state.text end
    end
end

-- One versioned string per stable entity name. No source files are opened.
local function encode(s)
    local text = (s.text or ""):gsub(".", function(c) return ("%02X"):format(c:byte()) end)
    return table.concat({"1",s.x,s.y,s.w,s.h,s.color,text}, "|")
end

local function decode(record, textAllowed)
    local x,y,w,h,c,t = record:match("^1|([^|]+)|([^|]+)|([^|]+)|([^|]+)|([^|]+)|([%x]*)$")
    if not x or #t > 480 or #t%2 ~= 0 or not rgba(c) then return end
    x,y,w,h = number(x,-32768,32768),number(y,-32768,32768),number(w,textAllowed and 0 or 1,8192),number(h,textAllowed and 0 or 1,8192)
    if not (x and y and w and h) then return end
    t = t:gsub("%x%x", function(pair) return string.char(tonumber(pair,16)) end)
    if not utf8.len(t) or t:find("%z") then return end
    return {x=x,y=y,w=w,h=h,color=c,text=textAllowed and t or nil}
end

function Editor:message(text)
    if self.status then self.status.text = text end
    Log.print("[Interface Editor] "..text)
end

function Editor:init()
    if self.items then return end
    self.items,self.undoStack,self.redoStack,self.dirty,self.keys = {},{},{},{},{}
    self.profile = self.profile or "default"
    assert(self.profile:match("^[%w_%-]+$"), "Invalid editor profile")
    local names = {}
    for _, id in ipairs(self.scene:getEntityList()) do
        local name = self.scene:getEntityName(id)
        if names[name]==nil then names[name]=id else names[name]=false end
    end
    for _, entry in ipairs(self.targets or defaults) do
        local name,kind=entry[1],entry[2]
        local id=names[name]
        if #self.items>=MAX_TARGETS then break end
        if id and constructors[kind] then
            -- The host declares the component type. Lua 0.8.5 has no safe generic findComponent.
            local object=constructors[kind](self.scene,id)
            local item={object=object, kind=kind, name=name,
                key="nc_interface_"..self.profile.."_"..name:gsub(".",function(c) return ("%02x"):format(c:byte()) end)}
            local saved=decode(UserSettings.getStringForKey(item.key,""),kind=="button" or kind=="text")
            if saved then apply(item,saved) end
            self.items[#self.items+1]=item
        end
    end
    self.selected=#self.items>0 and 1 or nil
    RegisterEngineEvent(self,"onUpdate")
end

function Editor.attach(scene, targets, profile)
    local editor=setmetatable({scene=scene,targets=targets,profile=profile},Editor)
    editor:init()
    return editor
end

function Editor:commit(item,before,after)
    if encode(before)==encode(after) then return end
    apply(item,after)
    local undo=self.undoStack
    undo[#undo+1]={item=item,before=before,after=after}
    if #undo>MAX_HISTORY then table.remove(undo,1) end
    self.redoStack={}
    self.dirty[item]=true
end

function Editor:history(from,to,direction)
    local change=table.remove(from)
    if not change or not self.scene:isEntityCreated(change.item.object.entity) then return end
    apply(change.item,change[direction])
    to[#to+1]=change
    self.dirty[change.item]=true
    self:refresh()
end

function Editor:save()
    local count=0
    for item in pairs(self.dirty) do
        if self.scene:isEntityCreated(item.object.entity) then
            local text=encode(snapshot(item))
            UserSettings.setStringForKey(item.key,text)
            if UserSettings.getStringForKey(item.key,"")~=text then
                self:message("Could not verify save. Changes are still in memory.")
                return false
            end
            self.dirty[item]=nil
            count=count+1
        end
    end
    self:message(("Saved %d element(s) to UserSettings."):format(count))
    return true
end

function Editor:current()
    local item=self.items[self.selected]
    return item and self.scene:isEntityCreated(item.object.entity) and item or nil
end

local function place(object,x,y,w,h)
    object:setPosition(x,y,0)
    if w then object:setSize(w,h) end
    return object
end

function Editor:build()
    self.layer=Scene()
    self.camera=Camera(self.layer)
    self.camera.type=CameraType.CAMERA_UI
    self.layer:setCamera(self.camera)
    self.layer:setBackgroundColor(0,0,0,0)
    self.widgets={}
    local function keep(widget) self.widgets[#self.widgets+1]=widget;return widget end

    self.proxy=keep(place(Image(self.layer),0,0,1,1))
    self.proxy:setColor(.26,.56,.84,.18)
    local events=self.proxy:getUIComponent()
    RegisterEvent(self,events.onPointerDown,"pointerDown")
    RegisterEvent(self,events.onDragStart,"dragStart")
    RegisterEvent(self,events.onDrag,"dragMove")
    RegisterEvent(self,events.onDragEnd,"dragEnd")

    self.panel=keep(place(Image(self.layer),8,8,280,366))
    self.panel:setColor(.09,.11,.12,.98)
    local function label(text,x,y)
        local o=keep(place(Text(self.layer),x,y))
        o.text=text
        o.fontSize=14
        o:getUILayoutComponent().ignoreEvents=true
        self.panel:addChild(o)
        o:setPosition(x,y,0)
        return o
    end
    local function button(text,x,y,w,method)
        local o=keep(Button(self.layer))
        self.panel:addChild(o)
        place(o,x,y,w,28)
        o.label=text
        o.labelFontSize=13
        o:setColorNormal(.16,.20,.23,1)
        o:setColorHovered(.23,.30,.35,1)
        o:setColorPressed(.30,.39,.46,1)
        o.focusable=false
        RegisterEvent(self,o:getUIComponent().onClick,method)
        return o
    end
    label("Doriax Interface Editor",12,8)
    self.selection=label("",12,36)
    button("Prev",12,58,70,"previous")
    button("Next",88,58,70,"next")
    self.fields={}
    for i, key in ipairs({"X","Y","Width","Height","Color","Text"}) do
        local y=94+(i-1)*30
        label(key,12,y+4)
        local field=keep(TextEdit(self.layer))
        self.panel:addChild(field)
        place(field,84,y,182,25)
        field.fontSize=13
        field.maxTextSize=key=="Text" and 120 or 16
        field:setColor(.15,.18,.20,1)
        field:setTextColor(.95,.96,.97,1)
        self.fields[i]=field
    end
    button("Apply",12,282,74,"inspector")
    button("Save",94,282,74,"saveFromPanel")
    button("Preview",176,282,90,"toggle")
    label("F1 preview   Tab select   Ctrl+Z/Y",12,319)
    self.status=label("",12,341)
end

function Editor:refresh()
    if not self.layer then return end
    local item=self:current()
    self.proxy.visible=item~=nil
    self.proxy:getUILayoutComponent().ignoreEvents=not item
    self.selection.text=item and ("%s (%d/%d)"):format(item.name,self.selected,#self.items) or "No configured UI elements"
    if not item then
        for _,field in ipairs(self.fields) do field.text="";field.disabled=true end
        return
    end
    local state=snapshot(item)
    local values={state.x,state.y,state.w,state.h,state.color,state.text or ""}
    for i,field in ipairs(self.fields) do
        field.disabled=(i==6 and state.text==nil) or
            (item.kind=="text" and ((i==3 and not item.object.fixedWidth) or
                                   (i==4 and not item.object.fixedHeight)))
        field.text=i<=4 and ("%.3f"):format(values[i]):gsub("%.?0+$","") or values[i]
    end
    self:syncProxy(item)
end

function Editor:syncProxy(item)
    local p=item.object:getWorldPosition()
    place(self.proxy,p.x,p.y,math.max(1,item.object.width),math.max(1,item.object.height))
end

function Editor:choose(step)
    if not self.active or #self.items==0 then return end
    self:dragEnd()
    self.selected=(self.selected-1+step)%#self.items+1
    self:refresh()
end
function Editor:previous() self:choose(-1) end
function Editor:next() self:choose(1) end

function Editor:inspector()
    local item=self:current()
    if not self.active or not item then return end
    local f,before=self.fields,snapshot(item)
    local after={x=number(f[1].text,-32768,32768), y=number(f[2].text,-32768,32768),
        w=f[3].disabled and before.w or number(f[3].text,1,8192),
        h=f[4].disabled and before.h or number(f[4].text,1,8192),
        color=f[5].text, text=before.text~=nil and f[6].text or nil}
    if not (after.x and after.y and after.w and after.h and rgba(after.color)) or
       (after.text and (not utf8.len(after.text) or #after.text>240)) then
        self:message("Check size, position or #RRGGBB[AA].")
        return
    end
    after.w,after.h=math.floor(after.w+.5),math.floor(after.h+.5)
    after.color=colorHex(rgba(after.color))
    self:commit(item,before,after)
    self:refresh()
    return true
end

function Editor:saveFromPanel()
    if self.active and (not self:current() or self:inspector()) then self:save() end
end

function Editor:pointerDown()
    local p=Input.getMousePosition()
    self.pointerX,self.pointerY=p.x,p.y
end

function Editor:dragStart()
    local item=self:current()
    if not self.active or not item then return end
    local before=snapshot(item)
    local p=Input.getMousePosition()
    self.drag={item=item,before=before,x=self.pointerX or p.x,y=self.pointerY or p.y}
end
function Editor:dragMove()
    local drag=self.drag
    if not self.active or not drag or self:current()~=drag.item then return end
    local p=Input.getMousePosition()
    local o,before=drag.item.object,drag.before
    local function clamp(v) return math.max(-32768,math.min(32768,v)) end
    o:setPosition(clamp(before.x+p.x-drag.x),clamp(before.y+p.y-drag.y),o.position.z)
    self:syncProxy(drag.item)
end
function Editor:dragEnd()
    local drag=self.drag
    self.drag=nil
    if drag and self.scene:isEntityCreated(drag.item.object.entity) then
        self:commit(drag.item,drag.before,snapshot(drag.item))
        self:refresh()
    end
end

function Editor:toggle()
    if self.active then
        self:dragEnd()
        self.active=false
        for _,item in ipairs(self.items) do
            if item.oldIgnore~=nil and self.scene:isEntityCreated(item.object.entity) then
                item.object:getUILayoutComponent().ignoreEvents=item.oldIgnore
            end
            item.oldIgnore=nil
        end
        Engine.removeScene(self.layer)
        return
    end
    if not self.layer then self:build() end
    self.active=true
    for _,item in ipairs(self.items) do
        if self.scene:isEntityCreated(item.object.entity) then
            local layout=item.object:getUILayoutComponent()
            item.oldIgnore,layout.ignoreEvents=layout.ignoreEvents,true
        end
    end
    Engine.addSceneLayer(self.layer)
    self:refresh()
end

function Editor:edge(key)
    local down=Input.isKeyPressed(key)
    local pressed=down and not self.keys[key]
    self.keys[key]=down
    return pressed
end

function Editor:onUpdate()
    if not Engine.isSceneRunning(self.scene) then
        if self.active then self:toggle() end
        return
    end
    if self:edge(Input.KEY_F1) then self:toggle() end
    if not self.active then return end
    local mouse=Input.isMousePressed(Input.MOUSE_BUTTON_LEFT)
    if not mouse and self.mouse and self.drag then self:dragEnd() end
    self.mouse=mouse
    if self.active and not self.drag and self:current() then self:syncProxy(self:current()) end
    local tab=self:edge(Input.KEY_TAB)
    local left,right=self:edge(Input.KEY_LEFT),self:edge(Input.KEY_RIGHT)
    local up,down=self:edge(Input.KEY_UP),self:edge(Input.KEY_DOWN)
    local undo,redo,save=self:edge(Input.KEY_Z),self:edge(Input.KEY_Y),self:edge(Input.KEY_S)
    local shift=Input.isKeyPressed(Input.KEY_LEFT_SHIFT) or Input.isKeyPressed(Input.KEY_RIGHT_SHIFT)
    local ctrl=Input.isKeyPressed(Input.KEY_LEFT_CONTROL) or Input.isKeyPressed(Input.KEY_RIGHT_CONTROL)
    if ctrl and save then self:saveFromPanel();return end
    for _, field in ipairs(self.fields) do
        if field:getUIComponent().focused then return end
    end
    if tab then self:choose(shift and -1 or 1)
    elseif ctrl and undo then self:history(self.undoStack,self.redoStack,"before")
    elseif ctrl and redo then self:history(self.redoStack,self.undoStack,"after")
    elseif left or right or up or down then
        local item=self:current()
        if not item or self.drag then return end
        local before,after=snapshot(item),snapshot(item)
        local step=shift and 10 or 1
        after.x=after.x+(right and step or 0)-(left and step or 0)
        after.y=after.y+(down and step or 0)-(up and step or 0)
        self:commit(item,before,after)
        self:refresh()
    end
end

return Editor

