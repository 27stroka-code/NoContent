-- Optional standalone spawn/remove example; the default game does not load this file.
local ids = {}
local function spawn_stool()
    local index = #ids
    local columns = {0, -1.5, 1.5}
    local x = columns[(index % 3) + 1]
    local z = math.floor(index / 3) * 1.5
    local id, err = chair.spawn(x, 0, z)
    if id then
        ids[#ids + 1] = id
    else
        print("[CLIENT] spawn rejected: " .. err)
    end
end
function on_action(action)
    if action == "spawn" then
        spawn_stool()
    elseif action == "remove" and #ids > 0 then
        local ok, err = nc.remove(ids[#ids])
        if ok then table.remove(ids) else print("[CLIENT] remove rejected: " .. err) end
    end
end
demo = {}
function demo.last_id() return ids[#ids] end
local available, err = nc.list_spawnables()
assert(available, err)
print("[CLIENT] spawnables=" .. #available)
