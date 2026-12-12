if nc.session.get_state().world_preset ~= "physics_structural_lab.rig" then return {} end

local anchorY, weightY, beamY = 5.7, 2.65, 3.65
local rigs = {
    {x=-2.1, area=.0001, radius=.006, width=.045, name="THIN"},
    {x= 2.1, area=.0004, radius=.012, width=.090, name="THICK"},
}
local started, loaded, mode = false, false, 0
local gravity, elapsed, hudClock = 0, 0, 0
local source, peakCurrent, peakHeating

local function line(index, text)
    assert(nc.ui.widget("line_"..index, text, 1, .95, .97, 1, 1))
end

local function spawn(part, x, y, z)
    return assert(nc.physics.create_body{prefab="physics_structural_lab."..part, position={x,y,z}})
end

local function createLink(rig)
    rig.anchor = spawn("anchor", rig.x, anchorY, 0)
    rig.weight = spawn("weight", rig.x, weightY, 0)
    rig.body = assert(nc.physics.add_model(rig.weight, "core:rigid_body",
        {gravity_factor=0, linear_damping=0, sleeping=false}))
    local section = {material="core:concrete", area_m2=rig.area}
    if mode == 1 then
        section.area_m2, section.fatigue_cycles_at_limit = .0002, 3
    elseif mode == 3 then
        section.area_m2 = .0002
        assert(nc.physics.set_thermal(rig.weight, 293.15, 500, 350, 500, .35))
        assert(nc.physics.set_thermal(rig.anchor, 293.15, 500))
        assert(nc.physics.link_heat(rig.anchor, rig.weight, 10000))
    elseif mode == 4 then
        section.area_m2 = .0002
        assert(nc.physics.set_thermal(rig.weight, 293.15, 100, 294, 300, .25))
    end
    rig.joint = assert(nc.physics.create_joint{
        type="distance", a=rig.anchor, b=rig.weight, minimum=anchorY-weightY, maximum=anchorY-weightY,
        structural=section,
    })
end

local function createBeam(rig)
    rig.anchor = spawn("beam_mount", rig.x, beamY, -.8)
    rig.weight = spawn("beam", rig.x, beamY, 1)
    assert(nc.physics.add_model(rig.weight, "core:rigid_body",
        {gravity_factor=0, linear_damping=.1, angular_damping=.1, sleeping=false}))
    local thin = rig.radius < .01
    assert(nc.set_color(rig.weight, thin and .64 or .30, .45, thin and .28 or .65))
    local pivot = {rig.x,beamY,0}
    rig.joint = assert(nc.physics.create_joint{
        type="fixed", a=rig.anchor, b=rig.weight, axis={0,0,1}, anchor_a=pivot, anchor_b=pivot,
        flexure={material="core:steel", radius_m=rig.radius, plastic_rate_rad_s=.4, plastic_limit_rad=.22},
    })
    rig.peakMoment, rig.peakTwist = 0, 0
end

local function createCircuit()
    local rig = rigs[1]
    createLink(rig)
    source = spawn("anchor", 2.1, 1.35, 0)
    assert(nc.physics.set_circuit_edge(source, rig.anchor, {resistance_ohm=1, emf_v=600, enabled=false}))
    assert(nc.physics.set_circuit_edge(rig.anchor, rig.weight, {resistance_ohm=2, heat_body=rig.weight, requires_joint=true}))
    assert(nc.physics.set_circuit_edge(rig.weight, source, {resistance_ohm=3}))
    peakCurrent, peakHeating = 0, 0
end

local function reset()
    for _, body in ipairs(nc.physics.get_snapshot().bodies) do assert(nc.remove(body.entity)) end
    if mode == 2 then
        for _, rig in ipairs(rigs) do createBeam(rig) end
        assert(nc.camera.set_mode{experimental_version=0, mode="fixed", body_control=false,
            position={5.1,6.4,8.7}, target={0,3.35,.15}})
    else
        if mode == 4 then
            createCircuit()
        else
            for _, rig in ipairs(rigs) do createLink(rig) end
        end
        assert(nc.camera.set_mode{experimental_version=0, mode="fixed", body_control=false,
            position={.2,5.6,11.8}, target={0,3.15,0}})
    end
    loaded, gravity, elapsed = false, 0, 0
end

local function action(name, key, callback)
    assert(nc.input.register_action(name, {default_key=key, consume=true}))
    assert(nc.events.on("action:"..name, function(e)
        if started and e.data.phase == "pressed" then callback() end
    end))
end

local function releaseWeight(rig)
    assert(nc.physics.update_model(rig.body, {gravity_factor=1}))
    assert(nc.wake(rig.weight))
end

action("load", "N", function()
    if loaded then return end
    loaded, gravity, elapsed = true, 1, 0
    if mode == 4 then
        releaseWeight(rigs[1])
        assert(nc.physics.set_circuit_edge(source, rigs[1].anchor, {resistance_ohm=1, emf_v=600, enabled=true}))
    elseif mode ~= 2 then
        for _, rig in ipairs(rigs) do releaseWeight(rig) end
    end
    if mode == 3 then
        local heater = rigs[1].anchor
        local mass = assert(nc.physics.get_body(heater)).mass
        assert(nc.physics.add_heat(heater, mass * 500 * (850 - 293.15)))
    end
end)
action("reset", "R", reset)
action("fatigue", "F", function()
    mode = (mode + 1) % 5
    reset()
end)
assert(nc.events.on("physics:result", function(event)
    local data = event.data
    if mode == 1 and data.kind == "joint_broken" and data.fatigue_failure == 1 and data.model == rigs[1].joint then
        releaseWeight(rigs[1])
    end
end))

local function updateLoad(dt)
    if not loaded then return end
    if mode == 2 then
        if elapsed >= 1 - 1e-9 then return end
        for _, rig in ipairs(rigs) do
            local section = assert(nc.physics.get_joint(rig.joint)).flexure
            rig.peakMoment = math.max(rig.peakMoment, section.bending_moment_nm or 0)
            rig.peakTwist = math.max(rig.peakTwist, math.abs(section.twist_moment_nm or 0))
            assert(nc.physics.apply_force(rig.weight, {0,-90,0}))
            assert(nc.physics.apply_torque(rig.weight, {0,0,50}))
        end
        elapsed = elapsed + dt
    elseif mode == 1 then
        elapsed = elapsed + dt
        if elapsed + 1e-9 < .3 then return end
        elapsed = math.max(0, elapsed - .3)
        if not assert(nc.physics.get_joint(rigs[1].joint)).broken then
            gravity = 1 - gravity
            assert(nc.physics.update_model(rigs[1].body, {gravity_factor=gravity}))
        end
    end
end

local function drawBeamTrial()
    line(1, "BENDING + TORSION / STEEL / 1 m LEVER")
    line(2, "N  Load for 1 s     R  Reset     F  Heat transfer")
    for index, rig in ipairs(rigs) do
        local section = assert(nc.physics.get_joint(rig.joint)).flexure
        nc.ui.beam(rig.x, beamY, -.46, rig.x, beamY, 0, .49,.51,.55, rig.width, .16)
        line(index+2, string.format("R %.0f mm  |  Peak %.0f / %.0f Nm  |  Plastic turn %.1f deg",
            section.radius_m*1000, rig.peakMoment, rig.peakTwist, math.deg(section.plastic_travel_rad)))
    end
end

local function drawThermalTrial()
    line(1, "HEAT TRANSFER / TWO IDENTICAL LINKS")
    line(2, "N  Load + heat left support     R  Reset     F  DC circuit")
    for index, rig in ipairs(rigs) do
        local thermal = assert(nc.physics.get_thermal(rig.weight))
        local heater = assert(nc.physics.get_thermal(rig.anchor))
        local joint = assert(nc.physics.get_joint(rig.joint))
        local pos = assert(nc.physics.get_body(rig.weight)).position
        if not joint.broken then
            nc.ui.beam(rig.x, anchorY-.225, 0, pos.x, pos.y+.325, pos.z, .75,.8,.85,.065,.16)
        end
        local warm = math.min(1, math.max(0, (thermal.temperature_k - 293.15)/250))
        assert(nc.set_color(rig.weight, .35+.65*warm, .52-.22*warm, .70-.55*warm))
        line(index+2, string.format("%s  Source %.0f K | Link %.0f K | Strength %.0f%% | %s",
            index==1 and "HEATED" or "CONTROL", heater.temperature_k, thermal.temperature_k,
            thermal.strength_factor*100, joint.broken and "FAILED" or loaded and "HOLDING" or "READY"))
    end
end

local function drawCircuitTrial()
    local rig = rigs[1]
    local sample = assert(nc.physics.get_circuit_edge(rig.anchor, rig.weight))
    local joint = assert(nc.physics.get_joint(rig.joint))
    local temp = assert(nc.physics.get_thermal(rig.weight))
    local weight = assert(nc.physics.get_body(rig.weight)).position
    local power = sample.heat_w > .01
    peakCurrent = math.max(peakCurrent, math.abs(sample.current_a))
    peakHeating = math.max(peakHeating, sample.heat_w)
    local function trace(ax,ay,bx,by)
        nc.ui.beam(ax,ay,0,bx,by,0, power and 1 or .37,power and .54 or .42,.18,.045,.16)
    end
    trace(2.1,1.35,2.1,anchorY)
    trace(2.1,anchorY,rig.x,anchorY)
    if not joint.broken then
        trace(rig.x,anchorY-.225,weight.x,weight.y+.325)
        trace(weight.x,weight.y-.325,2.1,1.35)
    end
    line(1, "DC CIRCUIT / 600 V / 1 + 2 + 3 OHM")
    line(2, "N  Power circuit     R  Reset     F  Strength")
    line(3, string.format("%.1f A | Joule heat %.0f W | Fuse %.2f C | %s",
        sample.current_a, sample.heat_w, temp.temperature_k-273.15,
        joint.broken and "OPEN" or loaded and "POWERED" or "READY"))
    line(4, string.format("Peak %.1f A / %.0f W | Joint strength %.0f%%",
        peakCurrent, peakHeating, temp.strength_factor*100))
end

local function drawTensionTrial()
    line(1, mode == 1 and "FATIGUE / SAME PEAK FORCE / 200 mm2 EACH" or
        "STRUCTURAL LAB / TWO 50 kg LOADS / SAME MATERIAL")
    line(2, "N  Start     R  Reset     F  " .. (mode == 1 and "Bending + torsion" or "Fatigue"))
    for index, rig in ipairs(rigs) do
        local joint = assert(nc.physics.get_joint(rig.joint))
        local section = joint.structural
        local pos = assert(nc.physics.get_body(rig.weight)).position
        if not joint.broken then
            nc.ui.beam(rig.x, anchorY-.225, 0, pos.x, pos.y+.325, pos.z,
                .75, .8, .85, rig.width, .16)
        end
        local reading = section.sample_available and string.format(
            " | %+.0f N | %+.2f MPa", section.axial_force_n, section.axial_stress_pa/1e6) or ""
        local status = joint.broken and "FAILED" or loaded and "HOLDING" or "READY"
        if mode == 1 then
            line(index+2, string.format("%s  %s  |  Fatigue %.0f%%%s",
                index == 1 and "CYCLIC" or "STEADY", status, section.fatigue_damage*100, reading))
        else
            line(index+2, string.format("%s  %.0f mm2  %s%s", rig.name, rig.area*1e6, status, reading))
        end
    end
end

return {
    on_start=function()
        assert(nc.ui.hud("ui/hud.json"))
        reset()
        started = true
    end,
    on_fixed_update=updateLoad,
    on_update=function(dt)
        if not started then return end
        hudClock = hudClock + dt
        if hudClock < .08 then return end
        hudClock = 0
        if mode == 2 then drawBeamTrial()
        elseif mode == 3 then drawThermalTrial()
        elseif mode == 4 then drawCircuitTrial()
        else drawTensionTrial() end
    end,
}
