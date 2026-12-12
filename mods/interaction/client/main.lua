local held
local cubes={}
local distance = assert(nc.settings.get("hold_distance"))
local throwSpeed = assert(nc.settings.get("throw_speed"))
local maxMass = assert(nc.settings.get("max_mass"))
local function note(s) nc.ui.notify(s) end
assert(nc.input.register_action("grab",{default_key="H"}))
assert(nc.input.register_action("throw",{default_key="J"}))
assert(nc.input.register_action("training_cube",{default_key="K"}))
assert(nc.events.on("entity:spawn",function(e) cubes[e.entity]=true end))
assert(nc.events.on("entity:removed",function(e) cubes[e.removed_id]=nil end))
assert(nc.events.on("action:training_cube",function(e)
    if e.data.phase~="pressed" then return end
    local count=0;for id in pairs(cubes) do if nc.get_entity(id) then count=count+1 end end
    if count>=6 then note("Six training cubes maximum");return end
    local p=nc.player.get_state();if not p then return end
    local ray=nc.world.raycast(2.4)
    if ray and ray.hit and ray.distance<1.1 then note("Move away from the wall/object first");return end
    local d=ray and math.min(2,ray.distance-.35) or 2
    local id=nc.spawn("interaction.training_cube",p.eye.x+p.direction.x*d,math.max(.4,p.eye.y+p.direction.y*d),p.eye.z+p.direction.z*d)
    if id then cubes[id]=true end
end))
assert(nc.events.on("action:grab",function(e)
    if e.data.phase~="pressed" then return end
    if held then held=nil;note("Released");return end
    local hit=nc.world.raycast(6)
    if not hit or not hit.entity then note("Aim at a prop within 6 metres");return end
    local entity=nc.get_entity(hit.entity)
    if not entity or not entity.dynamic or entity.mass>maxMass then note("This object cannot be grabbed");return end
    held=hit.entity;note("Holding. H: release / J: throw")
end))
assert(nc.events.on("action:throw",function(e)
    if e.data.phase~="pressed" or not held then return end
    local body,p=nc.get_entity(held),nc.player.get_state()
    if body and p then
        local power=math.min(body.mass*throwSpeed,9000)
        nc.apply_impulse(held,p.direction.x*power,p.direction.y*power,p.direction.z*power)
    end
    held=nil;note("Thrown")
end))
return {
    on_fixed_update=function(dt)
        if not held then return end
        local body,p=nc.get_entity(held),nc.player.get_state()
        if not body or not p then held=nil;return end
        local dx=p.eye.x+p.direction.x*distance-body.position.x
        local dy=p.eye.y+p.direction.y*distance-body.position.y
        local dz=p.eye.z+p.direction.z*distance-body.position.z
        if dx*dx+dy*dy+dz*dz>64 then held=nil;note("Object is out of reach");return end
        local function speed(v) return math.max(-15,math.min(15,v*7)) end
        local ok=nc.set_velocity(held,speed(dx),speed(dy)+.2,speed(dz))
        if not ok then held=nil end
    end,
    on_unload=function() held=nil;for id in pairs(cubes) do nc.remove(id) end end
}
