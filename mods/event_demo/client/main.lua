local ball
local hits = 0
assert(nc.events.on("entity:spawn", function(event)
    if event.data.restored and event.data.prefab_id == "event_demo.orb" then ball = event.entity end
end))
assert(nc.input.register_action("throw_object", {default_key = "G"}))
assert(nc.events.declare("wall_hit", {public = true}))

assert(nc.events.on("action:throw_object", function(event)
    if event.data.phase ~= "pressed" then return end
    if not ball or not nc.get_entity(ball) then
        ball = assert(nc.spawn("event_demo.orb", 0, 1.5, -1))
        assert(nc.set_velocity(ball, 0, 1, -8))
        print("EVENT_DEMO spawned")
    else
        assert(nc.apply_impulse(ball, 0, 3, -5))
        print("EVENT_DEMO impulse")
    end
end))

assert(nc.events.on("physics:contact_begin", function(event)
    if event.entity == ball and event.data.other_kind == "wall" then
        hits = hits + 1
        assert(nc.set_color(ball, 1, 0.25, 0.12))
        assert(nc.events.emit("custom:wall_hit", {hits = hits}))
        print("EVENT_DEMO wall_contact")
    end
end))
assert(nc.events.on("physics:contact_end", function(event)
    if event.entity == ball and event.data.other_kind == "wall" then
        print("EVENT_DEMO wall_separated")
    end
end))

return {
    on_unload = function()
        if ball and nc.get_entity(ball) then assert(nc.remove(ball)) end
        ball = nil
        print("EVENT_DEMO unloaded")
    end
}
