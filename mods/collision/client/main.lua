local charges,detonate={},false
local radius=assert(nc.settings.get("radius"))
local power=assert(nc.settings.get("power"))
local fuse=assert(nc.settings.get("fuse"))
local auto=nc.settings.get("auto_fuse")
local function note(s) nc.ui.notify(s) end
assert(nc.input.register_action("charge",{default_key="B"}))
assert(nc.input.register_action("detonate",{default_key="N"}))
assert(nc.events.declare("armed",{public=true}))
assert(nc.events.declare("exploded",{public=true}))
assert(nc.events.on("entity:spawn",function(e)
    if e.data.prefab_id=="collision.charge" then
        local state={age=e.data.restored and 1 or 0}
        if e.data.restored then local body=nc.get_entity(e.entity);if body and body.color.r>.99 and body.color.g<.2 then state.armed=true;state.timer=0 end end
        charges[e.entity]=state
    end
end))
assert(nc.events.on("entity:removed",function(e) charges[e.removed_id]=nil end))
assert(nc.events.on("action:charge",function(e)
    if e.data.phase~="pressed" then return end
    local count=0;for id in pairs(charges) do if nc.get_entity(id) then count=count+1 end end
    if count>=4 then note("Four charges maximum. N detonates them.");return end
    local p=nc.player.get_state();if not p then return end
    local ray=nc.world.raycast(2)
    if ray and ray.hit and ray.distance<1 then note("Move away from the wall/object first");return end
    local d=ray and math.min(1.7,ray.distance-.3) or 1.7
    local id=nc.spawn("collision.charge",p.eye.x+p.direction.x*d,math.max(.5,p.eye.y+p.direction.y*d),p.eye.z+p.direction.z*d)
    if id then charges[id]={age=0};nc.set_velocity(id,p.direction.x*4,p.direction.y*4+1,p.direction.z*4);note("Charge thrown. N: detonate. Crouch before blast!") end
end))
assert(nc.events.on("action:detonate",function(e) if e.data.phase=="pressed" then detonate=true end end))
assert(nc.events.on("physics:contact_begin",function(e)
    local c=charges[e.entity]
    if c and c.age>.15 and not c.armed then
        c.armed=true;c.timer=0;nc.set_color(e.entity,1,.12,.08)
        nc.events.emit("custom:armed",{entity=e.entity});note("Impact: charge armed")
    end
end))
local function radial(origin,target)
    local x,y,z=target.x-origin.x,target.y-origin.y,target.z-origin.z
    local d=math.sqrt(x*x+y*y+z*z)
    if d>=radius then return end
    local strength=power*(1-d/radius)
    local length=math.max(d,.25)
    return x/length*strength,math.max(.25,y/length)*strength,z/length*strength
end
local function explode(id,body)
    local origin=body.position
    for _,other in ipairs(nc.world.query_radius(origin.x,origin.y,origin.z,radius) or {}) do
        if other~=id then
            local entity=nc.get_entity(other)
            if entity and entity.dynamic then local x,y,z=radial(origin,entity.position);if x then nc.apply_impulse(other,x,y,z) end end
        end
    end
    local player=nc.player.get_state()
    if player then local x,y,z=radial(origin,player.position);if x then nc.player.apply_impulse(x,y,z) end end
    nc.remove(id);charges[id]=nil
    if next(charges)==nil then detonate=false end
    nc.events.emit("custom:exploded",{x=origin.x,y=origin.y,z=origin.z,radius=radius})
    note("Blast!")
end
return {
    on_fixed_update=function(dt)
        local any=false
        for id,c in pairs(charges) do
            any=true;c.age=c.age+dt
            if c.armed then c.timer=c.timer+dt end
            if detonate or (auto and c.armed and c.timer>=fuse) then
                local body=nc.get_entity(id);if body then explode(id,body) else charges[id]=nil end
                return -- One explosion per fixed tick, within command/event budgets.
            end
        end
        if not any then detonate=false end
    end,
    on_unload=function() for id in pairs(charges) do nc.remove(id) end end
}
