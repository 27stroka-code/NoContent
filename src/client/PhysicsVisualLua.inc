R"physics_visual(
local clock, eventVersion = ...
local profiles = {
    Low = {.4, 64, 12, 3},
    Medium = {1, 160, 28, 6},
    High = {1.45, 240, 44, 9},
    Ultra = {1.9, 320, 60, 12},
}
-- All routers in this Lua state share a budget. Existing UI caps still apply.
local available = {320, 60, 12}
local last = clock()
local function replenish(profile)
    local now = clock()
    for i = 1, 3 do
        local cap = profile[i + 1]
        available[i] = math.min(cap, available[i] + (now - last) * cap)
    end
    last = now
end

local function drawRing(beam, ring, p, nx, ny, nz, strength, segments)
    local horizontal = math.sqrt(nx * nx + nz * nz)
    local tx, tz = 1, 0
    if horizontal > .0001 then tx, tz = nz / horizontal, -nx / horizontal end
    local ux, uy, uz = ny * tz, nz * tx - nx * tz, -ny * tx
    local radius = .24 + .52 * strength
    local function point(i)
        local angle = 2 * math.pi * (i % segments) / segments
        local a, b = radius * math.cos(angle), radius * math.sin(angle)
        return p[1] + a * tx + b * ux, p[2] + b * uy, p[3] + a * tz + b * uz
    end
    local ax, ay, az = point(0)
    for i = 1, segments do
        local bx, by, bz = point(i)
        beam(ax, ay, az, bx, by, bz, ring.color[1], ring.color[2], ring.color[3], ring.width, ring.lifetime)
        ax, ay, az = bx, by, bz
    end
end

return function(routes, quality, ui)
    assert(type(routes) == "table" and #routes <= 64, "invalid_physics_visual_routes")
    local profile = assert(profiles[quality or "Medium"], "invalid_physics_visual_quality")
    ui = ui or nc.ui
    for _, route in ipairs(routes) do
        assert(type(route.event) == "string" and #(route.layers or {}) <= 8, "invalid_physics_visual_recipe")
    end
    local seen, order, cursor = {}, {}, 1
    local counters = {received = 0, matched = 0, duplicates = 0, limited = 0, particles = 0, beams = 0, sounds = 0}
    local router = {}

    function router:stats()
        local copy = {}
        for key, value in pairs(counters) do copy[key] = value end
        return copy
    end

    function router:present(event, options)
        counters.received = counters.received + 1
        if event.event_version ~= eventVersion or math.type(event.sequence) ~= "integer"
            or event.sequence < 1 or not event.point or not event.normal then
            return nil, "invalid_physics_visual_event"
        end
        options = options or {}
        local recipe, specificity
        for _, route in ipairs(routes) do
            if route.event == event.kind and route.style == options.style
                and (not route.material or route.material == event.material)
                and (not route.other_material or route.other_material == event.other_material) then
                local score = (route.material and 1 or 0) + (route.other_material and 1 or 0)
                if not recipe or score > specificity then recipe, specificity = route, score end
            end
        end
        if not recipe then return nil, "no_physics_visual_recipe" end
        local sequence = event.sequence
        if seen[sequence] then
            counters.duplicates = counters.duplicates + 1
            return nil, "duplicate_physics_visual_event"
        end
        if order[cursor] then seen[order[cursor]] = nil end
        order[cursor], seen[sequence] = sequence, true
        cursor = cursor % 256 + 1
        counters.matched = counters.matched + 1
        replenish(profile)

        local n, point = event.normal, event.point
        local nx, ny, nz = n.x, n.y, n.z
        local length = math.sqrt(nx * nx + ny * ny + nz * nz)
        if length > .0001 then nx, ny, nz = nx / length, ny / length, nz / length
        else nx, ny, nz = 0, 1, 0 end
        local facing = options.facing
        if facing and nx * facing[1] + ny * facing[2] + nz * facing[3] < 0 then
            nx, ny, nz = -nx, -ny, -nz
        end
        local offset = recipe.offset or 0
        local p = {point.x + nx * offset, point.y + ny * offset, point.z + nz * offset}
        local values = event.values or {}
        local signal = recipe.signal
        local strength = signal and math.max(.18, math.min(1, math.sqrt(
            math.max(0, values[signal.field] or 0) / signal.full))) or 1
        local limited = false
        for index, layer in ipairs(recipe.layers or {}) do
            if not layer.detached or (options.detached_fragments or 0) > 0 then
                local requested = math.max(1, math.min(96, math.floor(layer.count * (.3 + .7 * strength) * profile[1])))
                local count = math.min(requested, math.floor(available[1]))
                limited = limited or count < requested
                if count > 0 then
                    available[1] = available[1] - count
                    local ok = ui.particles({
                        kind = layer.kind, position = p, count = count,
                        size = layer.size * (.76 + .24 * strength), lifetime = layer.lifetime,
                        opacity = layer.opacity * (.48 + .52 * strength), color = layer.color, spread = layer.spread,
                        velocity = {nx * layer.outward, ny * layer.outward + layer.rise, nz * layer.outward},
                        drag = layer.drag, gravity = layer.gravity, expansion = layer.expansion,
                        seed = (event.presentation_seed or 1) + index - 1,
                    })
                    if ok then counters.particles = counters.particles + count end
                end
            end
        end
        local ring = recipe.ring
        if ring then
            local segments = math.max(6, math.min(20, math.floor(ring.segments * math.sqrt(profile[1]))))
            if available[2] < segments then limited = true
            else
                available[2] = available[2] - segments
                drawRing(ui.beam, ring, p, nx, ny, nz, strength, segments)
                counters.beams = counters.beams + segments
            end
        end
        local audio = false
        if recipe.sound then
            if available[3] < 1 then limited = true
            else
                available[3] = available[3] - 1
                audio = ui.sound(recipe.sound, math.min(.9, .23 + .63 * strength)) == true
                if audio then counters.sounds = counters.sounds + 1 end
            end
        end
        if limited then counters.limited = counters.limited + 1 end
        return true, audio
    end
    return router
end
)physics_visual"
