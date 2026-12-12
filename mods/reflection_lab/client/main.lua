if nc.session.get_state().world_preset ~= "reflection_lab.materials" then return {} end

local presets={
    {"core:mirror","Mirror"},
    {"core:polished_metal","Polished Metal"},
    {"core:glossy_paint","Glossy Paint"},
    {"core:rough_concrete","Rough Concrete"},
    {"core:matte_wood","Matte Wood"},
    {"core:ultra_black","Ultra-black"}
}
local colors={{.8,.11,.035},{.015,.64,.72},{.76,.48,.075},{.16,.4,.82}}
local samples, targets, strips={}, {}, {}
local selection, colorIndex=1, 0
local ready, freeCamera, alternate, targetMoved=false, false, false, false
local restored={sample={},target={},strip={}}
local elapsed=0
assert(nc.events.on("entity:spawn",function(event)
    if not event.data.restored then return end
    local name=event.data.prefab_id:match("^reflection_lab%.(%a+)$")
    if restored[name] then
        table.insert(restored[name],{id=event.entity,x=event.data.x})
    end
end))
local function position(index) return (index-3.5)*2.12 end

local function material()
    return assert(nc.entity.get_material(samples[selection])).visual
end

local function label()
    local visual=material()
    local line=string.format("%d  %s    Roughness %d%%    Metallic %d%%",
        selection,presets[selection][2],math.floor(visual.roughness*100+.5),math.floor(visual.metallic*100+.5))
    assert(nc.ui.label("sample",line,"top_right",0,0))
end

local function edit(property,value)
    assert(nc.entity.set_material_overrides(samples[selection],{visual={[property]=value}}))
    label()
end

local function overview()
    local position=alternate and {2.65,3.0,7.4} or {0,3.65,8.2}
    assert(nc.camera.set_mode{
        experimental_version=0,mode="fixed",position=position,target={0,.7,-1.1}
    })
    freeCamera=false
end

local function bind(action,key,callback)
    assert(nc.input.register_action(action,{default_key=key,consume=true}))
    assert(nc.events.on("action:"..action,function(event)
        if ready and event.data.phase=="pressed" then callback() end
    end))
end

local function setSelected(index)
    selection=index
    label()
end
for index=1,#presets do
    local sample=index
    bind("sample_"..index,tostring(index),function() setSelected(sample) end)
end
bind("roughness_down","J",function() edit("roughness",math.max(0,material().roughness-.1)) end)
bind("roughness_up","K",function() edit("roughness",math.min(1,material().roughness+.1)) end)
bind("metallic_down","U",function() edit("metallic",math.max(0,material().metallic-.1)) end)
bind("metallic_up","I",function() edit("metallic",math.min(1,material().metallic+.1)) end)
bind("color","P",function()
    colorIndex=colorIndex%#colors+1
    edit("base_color",colors[colorIndex])
end)
bind("reset","L",function()
    assert(nc.entity.set_material(samples[selection],presets[selection][1]))
    label()
end)
bind("view","M",function() alternate=not alternate;overview() end)
bind("camera","C",function()
    if freeCamera then overview()
    else
        assert(nc.camera.set_mode{experimental_version=0,mode="free",speed=4})
        freeCamera=true
    end
end)
local function moveReference(moved)
    local x=position(1)+(moved and .9 or 0)
    local z=moved and -2.35 or -1.8
    assert(nc.set_position(targets[1],x,.9,z))
    assert(nc.set_position(strips[1],x,1.62,z+.246))
    targetMoved=moved
end
bind("move_target","B",function()
    moveReference(not targetMoved)
end)

local function initialize()
    for index,rgb in ipairs(colors) do
        assert(nc.materials.register{
            id="reflection_lab:target_"..index,
            visual={base_color=rgb,roughness=1,metallic=0,
                emissive_color=rgb,emissive_strength=.28}
        })
    end
    local function spawn(kind,x,y,z,id)
        local handle=assert(nc.spawn("reflection_lab."..kind,x,y,z))
        assert(nc.entity.set_material(handle,id))
        return handle
    end
    if #restored.sample==#presets and #restored.target==#presets and #restored.strip==#presets then
        local function byId(left,right) return left.id<right.id end
        table.sort(restored.sample,byId)
        table.sort(restored.target,byId)
        table.sort(restored.strip,byId)
        for index=1,#presets do
            samples[index]=restored.sample[index].id
            targets[index]=restored.target[index].id
            strips[index]=restored.strip[index].id
        end
        targetMoved=restored.target[1].x>position(1)+.7
    else
        for _,group in pairs(restored) do
            for _,entity in ipairs(group) do assert(nc.remove(entity.id)) end
        end
        for index,preset in ipairs(presets) do
            local x=position(index)
            samples[index]=spawn("sample",x,.08,.86,preset[1])
            targets[index]=spawn("target",x,.90,-1.8,"reflection_lab:target_"..((index-1)%#colors+1))
            strips[index]=spawn("strip",x,1.62,-1.554,"core:emissive_panel")
        end
    end
    assert(nc.lighting.create("warm",{experimental_version=0,units="legacy",x=-5,y=4.2,z=.3,
        intensity=18,range=12,r=1,g=.88,b=.72,gi=true}))
    assert(nc.lighting.create("cool",{experimental_version=0,units="legacy",x=5,y=3.6,z=-2.2,
        intensity=16,range=12,r=.70,g=.84,b=1,gi=true}))
    overview()
    ready=true
    label()
    assert(nc.ui.label("controls","1-6 select   J/K roughness   U/I metallic   P color   L reset   B move target   M view   C fly","bottom_left",0,0))
end

return {
    on_update=function(dt)
        if ready then return end
        elapsed=elapsed+dt
        if elapsed>=.25 then initialize() end
    end
}
