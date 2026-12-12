local id = "coordinates"
local fields = {"x", "y", "z"}
local displayed = {}
local timer = 0

assert(nc.workspace.window{id=id, title="Координаты", x=72,y=44,width=192,height=140,min_width=160,min_height=130})
assert(nc.workspace.tool{id=id,title="Координаты",icon="textures/coordinates.png"})

local function draw()
    local state = nc.player.get_state()
    local feet = state.world_feet or state.feet
    for i, axis in ipairs(fields) do
        local value = feet[axis]
        if math.abs(value) < .005 then value = 0 end
        local label = string.format("%s   %.2f", axis:upper(), value)
        if displayed[axis] ~= label then
            displayed[axis] = label
            assert(nc.workspace.widget(id,{id=axis,kind="label",text=label,x=13,y=4+(i-1)*29,width=155,height=27}))
        end
    end
end

assert(nc.events.on("workspace:tool", function(event)
    if event.data.tool ~= id then return end
    if nc.workspace.get_window(id).open then assert(nc.workspace.close(id))
    else draw(); assert(nc.workspace.open(id)) end
end))

return {on_update = function(dt)
    timer = timer + dt
    if timer < .075 then return end
    timer = 0
    if nc.workspace.get_window(id).open then draw() end
end}
