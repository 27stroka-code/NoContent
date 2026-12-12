local prefab = "lab_block.block"
local block

assert(nc.events.on("entity:spawn", function(event)
    if event.data.restored and event.data.prefab_id == prefab then
        block = event.entity
    end
end))

assert(nc.input.register_action("toss", {default_key = "G"}))
assert(nc.events.on("action:toss", function(event)
    if event.data.phase ~= "pressed" then return end

    if not block or not nc.get_entity(block) then
        local id, err = nc.spawn(prefab, 0, 1.4, -1.8)
        if not id then
            print("lab_block spawn failed: " .. tostring(err))
            return
        end
        block = id
    end

    local lift = nc.settings.get("lift")
    assert(type(lift) == "number")
    local ok, err = nc.apply_impulse(block, 0, lift, -0.5)
    if not ok then print("lab_block impulse failed: " .. tostring(err)) end
end))

local function showControls()
    assert(nc.ui.label("controls", "G: create or toss a block", "bottom_left", 5, 1))
end

return {
    on_start = showControls,
    on_reload = function(entities)
        for _, entity in ipairs(entities) do
            if assert(nc.get_entity(entity)).prefabId == prefab then block = entity end
        end
        showControls()
    end
}
