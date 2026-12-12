local active = false
local function actions(enabled)
    assert(nc.input.set_action_enabled("fix_camera", enabled))
    assert(nc.input.set_action_enabled("move_body", enabled))
end
assert(nc.input.register_action("toggle_camera", {default_key="C", consume=true}))
assert(nc.input.register_action("fix_camera", {default_key="F", consume=true, enabled=false}))
assert(nc.input.register_action("move_body", {default_key="M", consume=true, enabled=false}))
local function set(mode, body)
    local ok, err = nc.camera.set_mode({experimental_version=0, mode=mode, body_control=body or false, speed=6})
    if not ok then nc.ui.notify("Camera: " .. tostring(err)); return false end
    active = mode ~= "player"
    actions(active)
    return true
end
assert(nc.events.on("action:toggle_camera", function(e)
    if e.data.phase ~= "pressed" then return end
    if set(active and "player" or "free") then
        nc.ui.notify(active and "Свободная камера · F — зафиксировать" or "Камера возвращена в игрока")
    end
end))
assert(nc.events.on("action:fix_camera", function(e)
    if e.data.phase ~= "pressed" or not active then return end
    local state = assert(nc.camera.get_state())
    local mode = state.mode == "fixed" and "free" or "fixed"
    if set(mode) then nc.ui.notify(mode == "fixed" and "Камера зафиксирована · M — управление телом" or "Свободная камера") end
end))
assert(nc.events.on("action:move_body", function(e)
    if e.data.phase ~= "pressed" or not active then return end
    local state = assert(nc.camera.get_state())
    if state.mode ~= "fixed" then return end
    local enabled = not state.body_control
    if set("fixed", enabled) then nc.ui.notify(enabled and "WASD — тело игрока · камера неподвижна" or "Тело остановлено · камера неподвижна") end
end))
return {on_update=function()
    if active then
        local state = nc.camera.get_state()
        if not state or state.owner ~= "you_are_a_camera" then active=false; actions(false) end
    end
end}
