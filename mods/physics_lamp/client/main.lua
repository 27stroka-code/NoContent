if nc.session.get_state().world_preset ~= "physics_lamp.bench" then return {} end

local physics = nc.physics
local prefix = "physics_lamp."
local entities = {}
local light, powered, releasePending, restoringWet
local lastSequence, hudTime = 0, 0
local ambient, warm = 293.15, 315
local surface = .415
local visuals = nc.physics_visual.new({
    {event = "fracture", sound = "audio/glass.wav", layers = {
        {kind = "spark", count = 12, size = .017, lifetime = .38, opacity = .75,
         color = {.63, .89, 1}, spread = {.94, .72, .92}, outward = .85, rise = .33,
         drag = 1, gravity = 3, expansion = 0},
    }},
    {event = "fluid_enter", style = "warm", sound = "audio/hiss.wav", layers = {
        {kind = "dust", count = 22, size = .13, lifetime = 1.05, opacity = .73,
         color = {.87, .93, 1}, spread = {.53, .34, .53}, outward = 0, rise = 1.26,
         drag = .64, gravity = 0, expansion = 1.35},
    }},
    {event = "fluid_enter", layers = {
        {kind = "ripple", count = 2, size = .22, lifetime = 1.18, opacity = .62,
         color = {.71, .92, 1}, spread = {0, 0, 0}, outward = 0, rise = 0,
         drag = 0, gravity = 0, expansion = 2.2},
    }},
}, "Medium", nc.ui)

local function spawn(name, position, material)
    local id = assert(physics.create_body({prefab = prefix .. name, position = position, material = material}))
    entities[name] = id
    return id
end

local function createLamp()
    local mount = spawn("mount", {-1.08, 2.25, -.15})
    local glass = spawn("glass", {0, 2.25, .39}, "core:glass")
    local filament = spawn("filament", {-.22, 2.25, .07}, "core:steel")
    assert(nc.entity.set_material_overrides(filament, {physics = {mass = 41.25}}))
    powered = nil
    releasePending, restoringWet = false, false
    spawn("tray", {.35, 0, .10})
    local water = spawn("water", {.35, surface, .10}, "physics_lamp:bath")
    assert(physics.set_fluid_volume(water, {
        min = {-1.38, .12 - surface, -1.06}, max = {1.38, 0, 1.06},
        density = 1000, drag_per_s = 8, temperature_k = ambient, cooling_per_s = 1.8,
    }))

    assert(physics.add_model(glass, "core:brittle_fracture", {
        cells_x = 1, cells_y = 1, fragment_pattern = "edge_chips",
        static_fragment = prefix .. "glass", dynamic_fragment = prefix .. "shard_center",
        chip_corner_fragment = prefix .. "shard_corner",
        chip_edge_x_fragment = prefix .. "shard_x", chip_edge_y_fragment = prefix .. "shard_y",
        young_modulus = 70e9, tensile_strength = 10e6, compressive_strength = 350e6,
        fracture_energy = 18, debris_budget = 12, debris_lifetime = 30,
    }))
    assert(physics.create_joint({type = "fixed", a = mount, b = filament, anchor_a = {-.22, 2.25, .07},
        anchor_b = {-.22, 2.25, .07}}))
    -- The active element is a 77 J/K lump inside the heavier falling assembly.
    assert(physics.set_thermal(filament, ambient, 77 / assert(physics.get_body(filament)).mass))
    assert(physics.set_circuit_edge(mount, glass, {resistance_ohm = 1, emf_v = 72}))
    assert(physics.set_circuit_edge(glass, filament, {resistance_ohm = 4, heat_body = filament}))
    assert(physics.set_circuit_edge(filament, mount, {resistance_ohm = 1}))
end

local function reset()
    local snapshot = physics.get_snapshot()
    for _, body in ipairs(snapshot.bodies) do assert(nc.remove(body.entity)) end
    entities = {}
    createLamp()
end

local function launch()
    if not entities.glass or not physics.get_body(entities.glass) or entities.striker then return end
    local striker = spawn("striker", {.31, 2.25, 4.1})
    assert(physics.add_model(striker, "core:rigid_body", {gravity_factor = 0, linear_damping = 0}))
    assert(physics.apply_impulse(striker, {0, 0, -1200}))
end

local function presentResults()
    for _, result in ipairs(assert(physics.results(lastSequence))) do
        lastSequence = result.sequence
        if result.kind == "fracture" and result.entity == entities.glass then
            entities.glass = nil
            releasePending = true
            visuals:present(result)
            if entities.striker then
                assert(nc.remove(entities.striker))
                entities.striker = nil
            end
        elseif result.kind == "fluid_enter" and result.entity == entities.filament and not restoringWet then
            local at = result.point
            result.point = {x = at.x, y = surface + .025, z = at.z}
            local thermal = assert(physics.get_thermal(entities.filament))
            visuals:present(result, {style = thermal.temperature_k >= warm and "warm" or nil})
        end
    end
    if restoringWet and physics.diagnostics().tick > 2 then restoringWet = false end
end

local function releaseLatch()
    for _, joint in ipairs(assert(physics.get_joints())) do
        if joint.a == entities.mount and joint.b == entities.filament then
            assert(physics.remove_joint(joint.handle))
            break
        end
    end
    releasePending = false
end

local function update(dt)
    presentResults()
    hudTime = hudTime + dt
    -- The glass is a trip switch. The separate steel latch releases on confirmation.
    if releasePending and physics.get_thermal(entities.filament) then releaseLatch() end
    if hudTime < .1 then return end
    hudTime = 0
    local temperature = assert(physics.get_thermal(entities.filament)).temperature_k
    local circuit = assert(physics.get_circuit_edge(entities.filament, entities.mount))
    local current = math.abs(circuit.current_a)
    local wet = assert(physics.get_fluid(entities.filament)).volume_entity ~= 0
    local active = current > .1
    if active ~= powered then
        powered = active
        assert(nc.lighting.patch(light, {experimental_version = 0, intensity = active and 160 or 0}))
        assert(nc.entity.set_material_overrides(entities.filament, {visual = {
            base_color = active and {.78, .32, .06} or {.24, .18, .13},
            emission = active and {2.6, .9, .19} or {0, 0, 0}, metallic = .3, roughness = .43,
        }}))
    end
    assert(nc.ui.widget("reading", string.format("THE LAMP   %.1f A  /  %.1f C", current, temperature - 273.15),
        .98, .93, .77, 1, 1))
    local status
    if wet then status = "CIRCUIT OPEN / WATER COOLING"
    elseif not entities.glass then status = "CIRCUIT OPEN"
    elseif temperature < warm then status = "HEATING / wait for 42 C to hear the hiss"
    else status = "POWERED / ready for impact" end
    assert(nc.ui.widget("status", status, .85, .92, .98, 1, 1))
end

return {
    on_start = function()
        if not nc.materials.exists("physics_lamp:bath") then
            assert(nc.materials.register({id = "physics_lamp:bath", physics = {density = 1000},
                visual = {base_color = {.11, .38, .51}, opacity = .48, alpha_mode = "blend", roughness = .22}}))
        end
        local snapshot = assert(physics.get_snapshot())
        for _, body in ipairs(snapshot.bodies) do
            entities[body.prefab:sub(#prefix + 1)] = body.entity
        end
        if #snapshot.events > 0 then lastSequence = snapshot.events[#snapshot.events].sequence end
        if not entities.filament then
            createLamp()
        elseif not entities.glass then
            releasePending = true
            local saved = assert(physics.get_body(entities.filament))
            restoringWet = saved.position.y < surface + .235
        end
        assert(nc.camera.set_mode({experimental_version = 0, mode = "fixed", body_control = false,
            position = {2.7, 2.68, 4.15}, target = {.18, 1.35, .08}}))
        assert(nc.ui.hud("ui/hud.json"))
        light = assert(nc.lighting.create("filament", {experimental_version = 0, units = "cd", intensity = 0,
            range = 3.3, x = -.22, y = 2.25, z = .21, r = 1, g = .54, b = .18, gi = false}))
        assert(nc.input.register_action("impact", {default_key = "N", consume = true}))
        assert(nc.input.register_action("reset", {default_key = "R", consume = true}))
        assert(nc.events.on("action:impact", function(e) if e.data.phase == "pressed" then launch() end end))
        assert(nc.events.on("action:reset", function(e) if e.data.phase == "pressed" then reset() end end))
    end,
    on_update = update,
}
