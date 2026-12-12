local visual = nc.physics_visual
local pod, dock
local configured, landed = false, false

local function drop()
    if not pod or not nc.get_entity(pod) then return end
    assert(nc.set_position(pod, 0.94, 3.2, -0.5))
    assert(nc.set_rotation(pod, 1, 0, 0, 0))
    assert(visual.play(pod, "Folded", 0.18))
    landed = false
end

assert(nc.input.register_action("drop_pod", {default_key="G"}))
assert(nc.events.on("action:drop_pod", function(event)
    if event.data.phase == "pressed" and configured then drop() end
end))

local function restore(key, x, y)
    local name = "signal_pod." .. key
    local id = tonumber(nc.files.read(key .. ".txt") or "")
    local old = id and nc.get_entity(id)
    if old and old.prefabId == name then return id end
    id = assert(nc.spawn(name, x, y, -0.5))
    assert(nc.files.write(key .. ".txt", tostring(id)))
    return id
end

return {
    on_start=function()
        dock = restore("dock", -0.95, 1.35)
        pod = restore("beacon", 0.94, 3.2)
    end,
    on_update=function()
        if not configured then
            if not visual.state(dock) or not visual.state(pod) then return end
            assert(visual.set_transform(dock, {0, 0.08, 0}, {0, 18, 0}, 0.9))
            configured = true
        end
        local body = nc.get_entity(pod)
        if body and body.grounded and not landed then
            assert(visual.play(pod, "Signal", 0.55))
            landed = true
        end
    end
}
