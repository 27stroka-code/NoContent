local kinds = {"playground.cube", "playground.ball", "playground.cylinder"}
local names = {"Concrete cube (16 kg)", "Rubber ball (2 kg)", "Cylinder (8 kg)"}
local choice, props = 1, {}
local limit = math.floor(assert(nc.settings.get("max_props")))
local speed = assert(nc.settings.get("launch_speed"))
local function note(s) nc.ui.notify(s) end
local function remember(e) props[e.entity] = true end
assert(nc.events.on("entity:spawn", remember))
assert(nc.events.on("entity:removed", function(e) props[e.removed_id] = nil end))
for name,key in pairs({spawn_prop="P",next_shape="X",clear_props="Z"}) do
    assert(nc.input.register_action(name, {default_key=key}))
end
assert(nc.events.on("action:next_shape", function(e)
    if e.data.phase=="pressed" then choice=choice%#kinds+1;note(names[choice]) end
end))
assert(nc.events.on("action:clear_props", function(e)
    if e.data.phase~="pressed" then return end
    for id in pairs(props) do nc.remove(id) end
    props={};note("Props cleared")
end))
assert(nc.events.on("action:spawn_prop", function(e)
    if e.data.phase~="pressed" then return end
    local count=0
    for id in pairs(props) do if nc.get_entity(id) then count=count+1 else props[id]=nil end end
    if count>=limit then note("Prop limit reached. Press Z to clear.");return end
    local p=nc.player.get_state();if not p then return end
    local ray=nc.world.raycast(2.7)
    if ray and ray.hit and ray.distance<1.2 then note("Move away from the wall/object first");return end
    local d=ray and math.min(2.3,ray.distance-0.45) or 2.3
    local id,err=nc.spawn(kinds[choice],p.eye.x+p.direction.x*d,math.max(.6,p.eye.y+p.direction.y*d),p.eye.z+p.direction.z*d)
    if not id then note(err);return end
    props[id]=true
    nc.set_velocity(id,p.direction.x*speed,p.direction.y*speed,p.direction.z*speed)
    note(names[choice])
end))
return {on_unload=function() for id in pairs(props) do nc.remove(id) end end}
