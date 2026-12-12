if nc.session.get_state().world_preset ~= "physics_friction_lab.ramp" then return {} end

local cases = {
    {id="ice",    label="ICE",    friction=.03, color={.38,.72,.86}, roughness=.22},
    {id="steel",  label="STEEL",  friction=.22, color={.43,.48,.56}, roughness=.32},
    {id="wood",   label="WOOD",   friction=.52, color={.59,.33,.14}, roughness=.7},
    {id="rubber", label="RUBBER", friction=.90, color={.16,.23,.18}, roughness=.92},
}
local cubeMaterial = "core:steel"
local angle, height = -.35, 3.8
local slopeX, slopeY = math.cos(angle), math.sin(angle)
local rotationW, rotationZ = math.cos(angle / 2), math.sin(angle / 2)
local cubeStart = {-4*slopeX - .605*slopeY, height - 4*slopeY + .605*slopeX, 0}
local selected = 1
local cube, ramp, rigid
local running, started = false, false
local enters, samples, exits, distance, speed
local simUpdate = 0
local frictionShown

local function line(index, text)
    assert(nc.ui.widget("line_"..index, text, 1, .95, .97, 1, 1))
end

local function draw()
    local case = cases[selected]
    line(1, string.format("FRICTION LAB / %s / %.1f deg", case.label, -math.deg(angle)))
    line(2, string.format("Pair friction %.2f | Travel %.2f m | Speed %.2f m/s", frictionShown or case.friction, distance, speed))
    local state = running and "RELEASED" or "READY"
    line(3, string.format("%s  |  Slide events: %d begin / %d update / %d end", state, enters, samples, exits))
    line(4, "1 Ice  |  2 Steel  |  3 Wood  |  4 Rubber  |  N Release  |  R Reset")
end

local function placeBox()
    if cube then assert(nc.remove(cube)) end
    cube = assert(nc.physics.create_body{prefab="physics_friction_lab.box", position=cubeStart, material=cubeMaterial})
    assert(nc.set_rotation(cube, rotationW, 0, 0, rotationZ))
    rigid = assert(nc.physics.add_model(cube, "core:rigid_body",
        {gravity_factor=0, linear_damping=0, angular_damping=0, ccd=true}))
    assert(nc.physics.observe_sliding(cube, true))
    running, frictionShown = false, nil
    enters, samples, exits, distance, speed = 0, 0, 0, 0, 0
end

local function selectSurface(index)
    selected = index
    assert(nc.entity.set_material(ramp, cases[selected].material))
    placeBox()
    draw()
end

local function action(name, key, callback)
    assert(nc.input.register_action(name, {default_key=key, consume=true}))
    assert(nc.events.on("action:"..name, function(e)
        if started and e.data.phase == "pressed" then callback() end
    end))
end

for index, case in ipairs(cases) do
    action(case.id, tostring(index), function() selectSurface(index) end)
end
action("reset", "R", placeBox)
action("release", "N", function()
    if running then return end
    assert(nc.physics.update_model(rigid, {gravity_factor=1}))
    assert(nc.wake(cube))
    running = true
    draw()
end)

assert(nc.events.on("physics:result", function(e)
    local data = e.data
    if data.body ~= cube or data.other_body ~= ramp then return end
    if data.kind == "slide_begin" then enters = enters + 1
    elseif data.kind == "slide_update" then samples = samples + 1
    elseif data.kind == "slide_end" then exits = exits + 1
    else return end
    frictionShown = data.effective_friction
end))

return {
    on_start=function()
        assert(nc.ui.hud("ui/hud.json"))
        for _, entity in ipairs(nc.physics.get_snapshot().bodies) do assert(nc.remove(entity.entity)) end
        local physical = assert(nc.materials.get(cubeMaterial)).physics
        for _, case in ipairs(cases) do
            case.material = "physics_friction_lab:"..case.id
            assert(nc.materials.register{id=case.material, physics=physical,
                visual={base_color=case.color, roughness=case.roughness}})
            assert(nc.physics.set_contact_rule(cubeMaterial, case.material, {friction=case.friction, restitution=0}))
        end
        ramp = assert(nc.physics.create_body{prefab="physics_friction_lab.ramp", position={0,height,0}})
        assert(nc.set_rotation(ramp, rotationW, 0, 0, rotationZ))
        assert(nc.camera.set_mode{experimental_version=0, mode="fixed", body_control=false,
            position={2.4,8.1,10.6}, target={-.8,3.9,0}})
        selectSurface(selected)
        started = true
    end,
    on_update=function(dt)
        if not started then return end
        simUpdate = simUpdate + dt
        if simUpdate < .10 then return end
        simUpdate = 0
        local state = assert(nc.physics.get_body(cube))
        distance = math.max(distance, (state.position.x-cubeStart[1])*slopeX +
            (state.position.y-cubeStart[2])*slopeY)
        speed = state.velocity.x*slopeX + state.velocity.y*slopeY
        draw()
    end,
}
