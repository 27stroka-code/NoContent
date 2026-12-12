if nc.session.get_state().world_preset ~= "physics_sheet_lab.bench" then return {} end

local p = nc.physics
local material, prefab = "physics_sheet_lab:cardboard", "physics_sheet_lab.panel"
local panel, demoTime, demoIndex, lastPose
local drawing, commit, hudClock = false, false, 0
local restoreStroke = true
local centerY, plane = 1.75, -1.5
local camera = {0, 2.35, 3.6}
local cursorSequence = 0

local function endpoints(at)
    return {at.x, at.y, plane + .30}, {at.x, at.y, plane - .30}
end
local function begin(at)
    local heel, tip = endpoints(at)
    assert(p.begin_sheet_cut(panel, heel, tip, 400, 1500, 1000, .024))
    lastPose = at
end
local function advance(at, finish)
    local heel, tip = endpoints(at)
    assert(p.sample_sheet_cut(panel, heel, tip, finish))
    lastPose = at
end
local function path(angle, x)
    local radius = .57 + .073 * math.sin(angle * 3)
    return {x = x + radius * math.cos(angle), y = centerY + radius * math.sin(angle)}
end
local function cursor()
    local hit = nc.workspace.cursor_hit()
    if not hit or not hit.hit or math.abs(hit.position.z - camera[3]) < .01 then return end
    local t = (plane - camera[3]) / (hit.position.z - camera[3])
    local x = camera[1] + t * (hit.position.x - camera[1])
    local y = camera[2] + t * (hit.position.y - camera[2])
    if t > 0 and math.abs(x) < 1.95 and math.abs(y - centerY) < 1.35 then
        return {x = x, y = y}
    end
end
local function toggle()
    if demoTime then return end
    if drawing then
        drawing, commit = false, true
    elseif not commit then
        local at = cursor()
        if at then begin(at); drawing = true end
    end
end
local function startDemo()
    if demoTime or drawing or commit then return end
    demoIndex = p.sheet_state(panel).holes == 0 and -.65 or .65
    begin(path(0, demoIndex))
    demoTime = 0
end
local function fixed(dt)
    if restoreStroke and p.diagnostics().tick > 0 then
        restoreStroke = false
        if p.sheet_state(panel).pending_segments > 0 then assert(p.finish_sheet_cut(panel)); return end
    end
    if commit then
        advance(lastPose, true)
        commit = false
    elseif demoTime then
        demoTime = math.min(1.2, demoTime + dt)
        advance(path(demoTime / 1.2 * 2 * math.pi, demoIndex), demoTime >= 1.2)
        if demoTime >= 1.2 then demoTime = nil end
    elseif drawing then
        local at = cursor()
        if at then
            advance(at, false)
        else
            advance(lastPose, true)
            drawing = false
        end
    end
end
local function update(dt)
    for _, event in ipairs(assert(p.results(cursorSequence))) do
        cursorSequence = event.sequence
        if event.kind == "sheet_cut_progress" and event.entity == panel then
            local a = event.point
            nc.ui.beam(a.x, a.y, plane + .018, event.values.local_end_x,
                centerY + event.values.local_end_y, plane + .018, 1, .76, .29, .009, 1.3)
        end
    end
    hudClock = hudClock + dt
    if hudClock < .12 then return end
    hudClock = 0
    local state = assert(p.sheet_state(panel))
    local status = drawing and "Tracing" or demoTime and "Test cut" or "Ready"
    assert(nc.ui.widget("status", string.format("%s   /   revision %d   /   holes %d   /   %.2f kg",
        status, state.revision, state.holes, state.mass_kg), .9, .94, .99, 1, 1))
end

return {
    on_start = function()
        if not nc.materials.exists(material) then
            assert(nc.materials.register({
                id = material, physics = {density = 170, friction = .44, restitution = .05,
                    mechanics = {fracture_energy = 95, shear_yield_strength = 32000,
                        compressive_strength = 14000, cross_grain_factor = 1.35}},
                visual = {base_color = {.72, .46, .24}, roughness = .95},
            }))
        end
        for _, body in ipairs(assert(p.get_snapshot()).bodies) do
            local sheet = p.sheet_state(body.entity)
            if sheet and not sheet.detached then panel = body.entity end
        end
        if not panel then
            panel = assert(p.create_body({prefab = prefab, position = {0, centerY, plane}, material = material}))
            assert(p.set_sheet(panel))
        end
        assert(nc.camera.set_mode({experimental_version = 0, mode = "fixed", body_control = false,
            position = camera, target = {0, 1.35, plane}}))
        assert(nc.ui.hud("ui/hud.json"))
        assert(nc.input.register_action("trial", {default_key = "N", consume = true}))
        assert(nc.events.on("action:trial", function(e) if e.data.phase == "pressed" then startDemo() end end))
        assert(nc.workspace.register_interaction("sheet_trace"))
        assert(nc.workspace.activate_interaction("sheet_trace"))
        assert(nc.events.on("workspace:cursor", function(e)
            if e.data.interaction == "sheet_trace" then toggle() end
        end))
        assert(nc.events.on("workspace:key", function(e)
            if e.data.window ~= "" or e.data.key ~= 69 or not e.data.down then return end
            if nc.workspace.get_state().held ~= 0 then nc.workspace.drop(); return end
            local hit = nc.workspace.cursor_hit()
            local shape = hit and hit.entity ~= 0 and p.sheet_state(hit.entity)
            if shape and shape.detached then nc.workspace.grab(hit.entity) end
        end))
        assert(nc.events.on("workspace:mode", function(e)
            if not e.data.active and drawing then drawing, commit = false, true end
        end))
    end,
    on_fixed_update = fixed,
    on_update = update,
}
