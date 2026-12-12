local Anim = require("PhysicAnim")
local Editor = {}
Editor.__index = Editor
local axis = {x=1,y=2,z=3}
local axes = {"x","y","z"}
local bounds = {translation=2,rotation=180,scale=1,bone=180,morph=1}
local graph = {x=526,y=115,w=394,h=230}
local axisColors = {{.92,.34,.29},{.35,.90,.48},{.33,.58,1}}
local function clamp(x,a,b) return math.max(a,math.min(b,x)) end
local function copyVector(v) return {v.x,v.y,v.z} end
local function defaultRecipe()
    return {version=1,id="impact",mode="event",event="impact",duration=.45,curves={
        {metric="impulse",interpolation="smooth",target={kind="translation",axis="y"},keys={{0,0},{45,.12},{100,.38}}},
        {metric="angle",interpolation="linear",target={kind="rotation",axis="z"},keys={{0,0},{45,12},{90,27}}},
    }}
end
local function rotation(v)
    local x,y,z=math.rad(v[1])*.5,math.rad(v[2])*.5,math.rad(v[3])*.5
    local cx,sx,cy,sy,cz,sz=math.cos(x),math.sin(x),math.cos(y),math.sin(y),math.cos(z),math.sin(z)
    return Quaternion(cx*cy*cz+sx*sy*sz,sx*cy*cz-cx*sy*sz,cx*sy*cz+sx*cy*sz,cx*cy*sz-sx*sy*cz)
end
local function list(map)
    local out={}
    for key in pairs(map or {}) do out[#out+1]=key end
    table.sort(out)
    return out
end
function Editor:current() return self.recipe.curves[self.selected] end
function Editor:message(text) self.status.text=text end
function Editor:record(before)
    if Anim.encode(self.recipe)==before then return end
    self.undo[#self.undo+1]=before
    if #self.undo>32 then table.remove(self.undo,1) end
    self.redo={}
end
function Editor:change(action)
    local before=assert(Anim.encode(self.recipe))
    action(self:current())
    local ok,reason=Anim.validate(self.recipe)
    if not ok then self.recipe=assert(Anim.decode(before));self:message(reason);return end
    self:record(before);self:refresh()
end
function Editor:history(undo)
    local from,to=self.undo,self.redo
    if not undo then from,to=to,from end
    local saved=table.remove(from)
    if not saved then return end
    to[#to+1]=assert(Anim.encode(self.recipe))
    self.recipe=assert(Anim.decode(saved))
    self.selected=math.min(self.selected,#self.recipe.curves);self.key=1
    self.refreshFilter()
    self:refresh()
end

function Editor:preview(weight)
    weight=weight or 1
    local p,s,r={0,0,0},{0,0,0},{0,0,0}
    local bones,morphs={},{}
    for _,output in ipairs(Anim.evaluate(self.recipe,self.inputs)) do
        local t=output.target
        local index=axis[t.axis]
        local value=output.value*weight
        if t.kind=="translation" then p[index]=value
        elseif t.kind=="rotation" then r[index]=value
        elseif t.kind=="scale" then s[index]=value
        elseif t.kind=="morph" and self.baseMorphs[t.name] then
            morphs[t.name]=self.baseMorphs[t.name]+(output.value-self.baseMorphs[t.name])*weight
        elseif t.kind=="bone" then
            bones[t.name]=bones[t.name] or {0,0,0}
            bones[t.name][index]=value
        end
    end
    local b=self.base
    local offset=b.rotation*Vector3(p[1],p[2],p[3])
    self.object:setPosition(b.position[1]+offset.x,b.position[2]+offset.y,b.position[3]+offset.z)
    self.object.rotation=b.rotation*rotation(r)
    self.object.scale=Vector3(b.scale[1]*(1+math.max(-.95,s[1])),b.scale[2]*(1+math.max(-.95,s[2])),
        b.scale[3]*(1+math.max(-.95,s[3])))
    if self.model then
        for name,value in pairs(self.baseMorphs) do self.object:setMorphWeight(name,morphs[name] or value) end
        for name,value in pairs(self.baseBones) do self.object:getBone(name).rotation=value*rotation(bones[name] or {0,0,0}) end
    end
end

function Editor:cycleMetric()
    local available=Anim.metrics()
    self:change(function(curve)
        local index=0
        for i,m in ipairs(available) do if m.id==curve.metric then index=i;break end end
        local nextMetric=available[index%#available+1]
        local a,b=curve.keys[1][1],curve.keys[#curve.keys][1]
        for _,k in ipairs(curve.keys) do
            k[1]=nextMetric.minimum+(k[1]-a)/(b-a)*(nextMetric.maximum-nextMetric.minimum)
        end
        curve.metric=nextMetric.id
    end)
end
function Editor:target(kind,name)
    self:change(function(c)
        c.target={kind=kind,axis=c.target.axis,name=name}
        for _,key in ipairs(c.keys) do key[2]=clamp(key[2],kind=="morph" and 0 or -bounds[kind],bounds[kind]) end
    end)
end
function Editor:cycleTarget()
    local values={{"translation"},{"rotation"},{"scale"}}
    for _,name in ipairs(list(self.baseBones)) do values[#values+1]={"bone",name} end
    for _,name in ipairs(list(self.baseMorphs)) do values[#values+1]={"morph",name} end
    local target=self:current().target
    local index=0
    for i,entry in ipairs(values) do if target.kind==entry[1] and target.name==entry[2] then index=i;break end end
    local nextTarget=values[index%#values+1]
    self:target(nextTarget[1],nextTarget[2])
end
function Editor:addKey()
    local c=self:current()
    local x=self.inputs[c.metric]
    if #c.keys>=12 then return end
    for i=2,#c.keys do
        if x>c.keys[i-1][1] and x<c.keys[i][1] then
            self:change(function(curve) table.insert(curve.keys,i,{x,Anim.sample(curve,x)});self.key=i end)
            return
        end
    end
end
function Editor:range()
    local first,last=tonumber(self.minimum.text),tonumber(self.maximum.text)
    if not (first and last and first<last and math.abs(first)<=1e9 and math.abs(last)<=1e9) then
        self:message("Enter a finite increasing range.");return
    end
    self:change(function(c)
        local a,b=c.keys[1][1],c.keys[#c.keys][1]
        for _,k in ipairs(c.keys) do k[1]=first+(k[1]-a)/(b-a)*(last-first) end
    end)
end
function Editor:refresh()
    self.previewRemaining=nil
    local c=self:current()
    local a,b=c.keys[1][1],c.keys[#c.keys][1]
    self.inputs[c.metric]=clamp(self.inputs[c.metric] or a,a,b)
    self.minimum.text=("%.6g"):format(a);self.maximum.text=("%.6g"):format(b)
    local unit=""
    for _,entry in ipairs(Anim.metrics()) do if entry.id==c.metric then unit=entry.unit;break end end
    self.caption.text=("Curve %d/%d   %s (%s) > %s %s %s"):format(self.selected,#self.recipe.curves,
        c.metric,unit,c.target.kind,c.target.name or "",c.target.axis:upper())
    self.readout.text=("%.3f %s > %.3f  |  %s"):format(self.inputs[c.metric],unit,
        Anim.sample(c,self.inputs[c.metric]),c.interpolation)
    self.renderGraph:clearLines()
    local low,hi=c.target.kind=="morph" and 0 or -bounds[c.target.kind],bounds[c.target.kind]
    local function point(x,y)
        return graph.x+graph.w*(x-a)/(b-a),graph.y+graph.h*(hi-y)/(hi-low)
    end
    local function line(x1,y1,x2,y2,color) self.renderGraph:addLine(Vector3(x1,y1,0),Vector3(x2,y2,0),color) end
    for i=0,4 do
        local x,y=graph.x+i*graph.w/4,graph.y+i*graph.h/4
        local color=Vector3(.24,.28,.33)
        line(x,graph.y,x,graph.y+graph.h,color);line(graph.x,y,graph.x+graph.w,y,color)
    end
    local previousX,previousY=point(a,Anim.sample(c,a))
    for i=1,48 do
        local input=a+(b-a)*i/48
        local x,y=point(input,Anim.sample(c,input))
        line(previousX,previousY,x,y,Vector3(1,.55,.24))
        previousX,previousY=x,y
    end
    local cursor=point(self.inputs[c.metric],0)
    line(cursor,graph.y,cursor,graph.y+graph.h,Vector3(.40,.74,.91))
    self.points={}
    for i,k in ipairs(c.keys) do
        local x,y=point(k[1],k[2])
        self.points[i]={x,y}
        local color=i==self.key and Vector3(1,.85,.58) or Vector3(.94,.94,.94)
        line(x-5,y,x+5,y,color);line(x,y-5,x,y+5,color)
    end
    self:preview()
end

function Editor:save()
    local data,reason=Anim.encode(self.recipe)
    if not data then self:message(reason);return nil,reason end
    UserSettings.setStringForKey(self.keyName,data)
    local file,err=io.open(self.exportPath,"wb")
    if not file then self:message("Saved preview. Export path could not be opened.");return nil,err end
    local written=file:write(data)
    local closed=file:close()
    if not written or not closed then self:message("Recipe export failed.");return nil,"export_failed" end
    self:message("Exported "..self.exportPath:match("[^/\\]+$"));return true
end

function Editor:mouse(x,y,down)
    local c=self:current()
    local low,hi=c.target.kind=="morph" and 0 or -bounds[c.target.kind],bounds[c.target.kind]
    if down and not self.down then
        if x>=graph.x-5 and x<=graph.x+graph.w+5 and y>=graph.y-5 and y<=graph.y+graph.h+5 then
            local best,distance=nil,12^2
            for i,point in ipairs(self.points) do
                local d=(x-point[1])^2+(y-point[2])^2
                if d<distance then best,distance=i,d end
            end
            if best then self.key=best;self.drag={kind="key",before=assert(Anim.encode(self.recipe))}
            else self.drag={kind="scrub"} end
        elseif x>=0 and x<490 and y>=135 and y<435 then
            self.drag={kind="viewport",y=y,value=c.keys[self.key][2],before=assert(Anim.encode(self.recipe))}
        end
    end
    if down and self.drag then
        local a,b=c.keys[1][1],c.keys[#c.keys][1]
        local input=a+(b-a)*clamp((x-graph.x)/graph.w,0,1)
        local key=c.keys[self.key]
        if self.drag.kind=="scrub" then self.inputs[c.metric]=input
        elseif self.drag.kind=="key" then
            if self.key>1 and self.key<#c.keys then
                local left,right=c.keys[self.key-1][1],c.keys[self.key+1][1]
                local margin=math.min((b-a)*.001,(right-left)*.25)
                key[1]=clamp(input,left+margin,right-margin)
            end
            key[2]=hi-(hi-low)*clamp((y-graph.y)/graph.h,0,1)
            self.inputs[c.metric]=key[1]
        else
            key[2]=clamp(self.drag.value+(self.drag.y-y)*(hi-low)/graph.h,low,hi)
            self.inputs[c.metric]=key[1]
        end
        self:refresh()
    elseif not down and self.drag then
        if self.drag.before then self:record(self.drag.before) end
        self.drag=nil
    end
    self.down=down
end

function Editor:onMouseDown(button,x,y)
    if button==Input.MOUSE_BUTTON_LEFT then self:mouse(x,y,true) end
end
function Editor:onMouseMove(x,y)
    if self.down then self:mouse(x,y,true) end
end
function Editor:onMouseUp(button,x,y)
    if button==Input.MOUSE_BUTTON_LEFT and self.down then
        self:mouse(x,y,true)
        self:mouse(x,y,false)
    end
end

function Editor:onUpdate()
    if not Engine.isSceneRunning(self.scene) then return end
    if self.down and not Input.isMousePressed(Input.MOUSE_BUTTON_LEFT) then
        local position=Input.getMousePosition()
        self:mouse(position.x,position.y,false)
    end
    if self.previewRemaining then
        self:preview(self.previewRemaining/self.recipe.duration)
        if self.previewRemaining==0 then self.previewRemaining=nil
        else self.previewRemaining=math.max(0,self.previewRemaining-math.min(Engine.deltatime,.1)) end
    end
    local function pressed(name)
        local key=Input["KEY_"..name]
        local now=Input.isKeyPressed(key)
        local edge=now and not self.keys[name]
        self.keys[name]=now
        return edge
    end
    local ctrl=Input.isKeyPressed(Input.KEY_LEFT_CONTROL) or Input.isKeyPressed(Input.KEY_RIGHT_CONTROL)
    local keyS,keyZ,keyY=pressed("S"),pressed("Z"),pressed("Y")
    if ctrl and keyS then self:save();return end
    if ctrl and keyZ then self:history(true);return end
    if ctrl and keyY then self:history(false);return end
    if self.drag then return end
    for _,field in ipairs(self.fields) do if field:getUIComponent().focused then return end end
    if not ctrl and pressed("G") then self:target("translation")
    elseif not ctrl and pressed("R") then self:target("rotation")
    elseif not ctrl and keyS then self:target("scale")
    elseif not ctrl and pressed("X") then self:change(function(c)c.target.axis="x" end)
    elseif not ctrl and keyY then self:change(function(c)c.target.axis="y" end)
    elseif not ctrl and keyZ then self:change(function(c)c.target.axis="z" end) end
end

function Editor.open(options)
    options=options or {}
    for id,metric in pairs(options.metrics or {}) do
        local ok,reason=Anim.registerMetric(id,metric)
        if not ok then return nil,reason end
    end
    local self=setmetatable({keyName="PhysicAnim:"..(options.profile or "preview"),exportPath=options.exportPath or
        "physic-anim.json",widgets={},handlers={},inputs={},undo={},redo={},keys={},selected=1,key=1,baseBones={},baseMorphs={}},Editor)
    self.recipe=Anim.decode(UserSettings.getStringForKey(self.keyName,"")) or defaultRecipe()
    Engine.setCanvasSize(960,540)
    self.scene=options.scene or Scene();self.scene:setBackgroundColor(.10,.12,.15,1)
    self.scene:setGlobalIllumination(.55,Vector3(1,1,1))
    self.camera=Camera(self.scene);self.camera:setPerspective(45,960/540,.1,80)
    self.camera:setPosition(3,2.1,5);self.camera:setTarget(1.65,.18,-1)
    self.scene:setCamera(self.camera)
    local light=Light(self.scene);light:setPosition(-2,4,4);light:setIntensity(16)
    if options.modelPath then
        self.model=Model(self.scene)
        if not self.model:loadGLTF(options.modelPath) then return nil,"model_load_failed" end
        self.object=self.model
        local model=self.model:getModelComponent()
        for _,name in ipairs(list(model.bonesNameMapping)) do self.baseBones[name]=self.model:getBone(name).rotation end
        for _,name in ipairs(list(model.morphNameMapping)) do self.baseMorphs[name]=self.model:getMorphWeight(name) end
    else
        self.object=Shape(self.scene);self.object:createBox(1.2,1.2,1.2);self.object:setColor(.30,.63,.74)
    end
    self.base={position=copyVector(self.object.position),rotation=self.object.rotation,scale=copyVector(self.object.scale)}
    self.gizmo=Lines(self.scene)
    for i,color in ipairs(axisColors) do
        local point={0,0,0};point[i]=1.45
        self.gizmo:addLine(Vector3(0,0,0),Vector3(point[1],point[2],point[3]),Vector3(color[1],color[2],color[3]))
    end
    self.layer=Scene();self.uiCamera=Camera(self.layer);self.uiCamera.type=CameraType.CAMERA_UI
    self.layer:setCamera(self.uiCamera);self.layer:setBackgroundColor(0,0,0,0)
    local function keep(object) self.widgets[#self.widgets+1]=object;return object end
    local panel=keep(Image(self.layer));panel:setPosition(500,0,0);panel:setSize(460,540);panel:setColor(.085,.096,.112,1)
    panel:getUILayoutComponent().ignoreEvents=true
    local function text(value,x,y,size)
        local item=keep(Text(self.layer));item.text=value;item.fontSize=size or 14;item:setPosition(x,y,0)
        item:getUILayoutComponent().ignoreEvents=true
        return item
    end
    local function button(label,x,y,w,action)
        local item=keep(Button(self.layer));item:setPosition(x,y,0);item:setSize(w,27);item.label=label
        item.labelFontSize=13;item.focusable=false;item:setColorNormal(.18,.22,.27,1);item:setColorHovered(.25,.32,.38,1)
        item:setLabelColor(.94,.95,.97,1)
        local handler={invoke=action};self.handlers[#self.handlers+1]=handler
        RegisterEvent(handler,item:getUIComponent().onClick,"invoke")
    end
    self.fields={}
    local function field(x,y,w,maxLength)
        local item=keep(TextEdit(self.layer));item:setPosition(x,y,0);item:setSize(w,26);item.fontSize=14
        item.maxTextSize=maxLength or 16;item:setColor(.16,.18,.22,1);item:setTextColor(.94,.95,.97,1)
        self.fields[#self.fields+1]=item
        return item
    end
    text("PhysicAnimEditor",520,12,24)
    text("G / R / S   X / Y / Z",16,18,16)
    text("Drag the preview to edit the selected key",16,477)
    self.caption=text("",520,48,14);self.readout=text("",520,76,15)
    self.renderGraph=keep(Lines(self.layer))
    self.minimum=field(520,390,85);self.maximum=field(612,390,85)
    local eventField,materialField,otherField=field(16,87,122,80),field(145,87,122,80),field(275,87,122,80)
    local function refreshFilter()
        eventField.text=self.recipe.event
        materialField.text=self.recipe.material or ""
        otherField.text=self.recipe.other_material or ""
    end
    self.refreshFilter=refreshFilter
    refreshFilter()
    text("Event",16,65,13);text("Material A",145,65,13);text("Material B",275,65,13)
    button("Apply",406,87,70,function()
        self:change(function()
            self.recipe.event=eventField.text
            self.recipe.material=materialField.text~="" and materialField.text or nil
            self.recipe.other_material=otherField.text~="" and otherField.text or nil
        end)
        refreshFilter()
    end)
    self.status=text("Drag the graph to scrub or move a key.",520,501,13)
    button("Curve",520,352,69,function()self.selected=self.selected%#self.recipe.curves+1;self.key=1;self:refresh()end)
    button("Input",598,352,68,function()self:cycleMetric()end)
    button("Target",676,352,71,function()self:cycleTarget()end)
    button("Linear / ease",755,352,111,function()self:change(function(c)c.interpolation=c.interpolation=="linear" and "smooth" or "linear" end)end)
    button("Range",705,390,68,function()self:range()end)
    button("+ key",782,390,66,function()self:addKey()end)
    button("- key",855,390,66,function()self:change(function(c)
        if self.key>1 and self.key<#c.keys then table.remove(c.keys,self.key);self.key=self.key-1 end
    end)end)
    button("+ curve",520,430,77,function()self:change(function()
        if #self.recipe.curves<3 then
            self.recipe.curves[#self.recipe.curves+1]=defaultRecipe().curves[1]
            self.selected=#self.recipe.curves;self.key=1
        end
    end)end)
    button("- curve",606,430,77,function()self:change(function()
        if #self.recipe.curves>1 then table.remove(self.recipe.curves,self.selected);self.selected=1;self.key=1 end
    end)end)
    button("Undo",693,430,68,function()self:history(true)end)
    button("Redo",769,430,68,function()self:history(false)end)
    button("Export",845,430,76,function()self:save()end)
    button("Event / State",520,466,123,function()self:change(function()
        self.recipe.mode=self.recipe.mode=="event" and "state" or "event"
        self:message("Input mode: "..self.recipe.mode)
    end)end)
    button("Input axes",654,466,104,function()self:change(function()
        self.recipe.space=self.recipe.space=="local" and "world" or "local"
        self:message("Input vectors: "..self.recipe.space)
    end)end)
    text("Time (s)",16,447,13)
    local duration=field(82,440,64)
    button("Play reaction",155,440,106,function()
        local value=tonumber(duration.text)
        if not value then self:message("Enter a duration from 0.05 to 10 seconds.");return end
        self:change(function()self.recipe.duration=value end)
        self.previewRemaining=self.recipe.duration
    end)
    for i,name in ipairs(axes) do
        button(name:upper(),275+(i-1)*34,440,30,function()self:change(function(c)c.target.axis=name end)end)
    end
    local refreshEventFields=self.refreshFilter
    self.refreshFilter=function()
        refreshEventFields()
        duration.text=("%.4g"):format(self.recipe.duration)
    end
    self.refreshFilter()
    if not options.scene then Engine.setScene(self.scene) end
    Engine.addSceneLayer(self.layer)
    if not options.scene then
        for _,name in ipairs({"onUpdate","onMouseDown","onMouseMove","onMouseUp"}) do
            RegisterEngineEvent(self,name)
        end
    end
    self:refresh()
    return self
end

return Editor
