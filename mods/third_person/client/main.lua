local held, scrolled = false, false
local distance, remembered = 0, 3.5
local minimum = 0.25

local function useDistance(metres)
    local mode = metres > minimum and "follow" or "player"
    local ok = nc.camera.set_mode{
        experimental_version = 0, mode = mode, distance = metres,
    }
    if not ok then return end
    distance = mode == "follow" and metres or 0
    if distance > 0 then remembered = distance end
end

assert(nc.input.register_action("perspective", {default_key = "F3", consume = true}))
assert(nc.events.on("action:perspective", function(event)
    if event.data.phase == "pressed" then
        held, scrolled = true, false
    elseif event.data.phase == "released" and held then
        held = false
        if not scrolled and not nc.player.get_state().cursor then
            useDistance(distance > 0 and 0 or remembered)
        end
    end
end))

assert(nc.events.on("input:scroll", function(event)
    if not held or event.data.y == 0 then return end
    scrolled = true
    useDistance(math.max(0, math.min(7, distance - 0.55 * event.data.y)))
end))

return {on_update = function()
    if distance > 0 and nc.camera.get_state().owner ~= "third_person" then distance = 0 end
end}
