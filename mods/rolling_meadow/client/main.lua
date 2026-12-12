local side = 10000
local edge = side / 2
local step = 4
local tile = 64
local bladeTile = 16
local coverSupported = nc.world.ground_cover_version == 1
local density = coverSupported and 8.6 or 1916 * 10 / (510 * 7)
local groundCover = coverSupported and .38 or 0
local falloffSupported = nc.world.scatter_falloff_version == 1
local transition = 2
local densityBands = {
    {radius=8, fraction=1},
    {radius=14, fraction=.68},
    {radius=21, fraction=.41},
    {radius=26, fraction=.16},
}
local session = nc.session.get_state()
local renderChunks = math.min(20, session.render_distance_chunks or 20)
local drawDistance = renderChunks * (session.chunk_size or 16)
local terrainRadius = drawDistance + 6
local detailRadius = math.min(densityBands[#densityBands].radius + transition, terrainRadius)
local focusStep = 2
local seed = 2166136261
for i = 1, #session.id do seed = ((seed ~ session.id:byte(i)) * 16777619) & 0x7fffffff end
local phase = (seed % 16381) * 0.001
local sin, cos = math.sin, math.cos
local function height(x, z)
    local hill = 0.5 + 0.5 * sin(x * 0.012 + z * 0.004 + phase + .6 * sin(z * .006))
    return 5 + 21 * hill * hill
        + 3.3 * sin(z * .017 - x * .008 + phase)
        + 1.9 * cos(x * .029 + z * .010 - phase)
end

local function sampledHeight(x, z)
    local sx, sz = math.floor((x + edge) / step) * step - edge, math.floor((z + edge) / step) * step - edge
    local u, v = (x - sx) / step, (z - sz) / step
    local a, c = height(sx, sz), height(sx + step, sz + step)
    if u > v then return a * (1 - u) + height(sx + step, sz) * (u - v) + c * v end
    return a * (1 - v) + height(sx, sz + step) * (v - u) + c * u
end

local running, canSave = false, false
local offsetX, offsetZ = 0, 0
local loaded, pending, retired = {}, {}, {}
local heightSamples = {}
local loadedCount = 0
local regionBudget = nc.world.region_limit - 2
local nextJob, nextRetire
local focusX, focusZ
local reportStreaming
local function tileIndex(p, size) return math.floor((p + edge) / size) end
local function tileID(x, z, grass) return (grass and "blades_" or "ground_") .. x .. "_" .. z end
local function snapped(p) return math.floor(p / focusStep + .5) * focusStep end

local function rebuild(x, z, actualX, actualZ)
    focusX, focusZ = x, z
    local focusKey = x .. "/" .. z
    local floorTile = tileID(tileIndex(actualX,tile),tileIndex(actualZ,tile),false)
    local wanted = {}
    pending, retired = {}, {}
    nextJob, nextRetire = 1, 1
    reportStreaming = false

    local function add(size, radius, grass)
        local last = math.ceil(side / size) - 1
        local minX, maxX = math.max(0,tileIndex(x-radius,size)), math.min(last,tileIndex(x+radius,size))
        local minZ, maxZ = math.max(0,tileIndex(z-radius,size)), math.min(last,tileIndex(z+radius,size))
        for iz = minZ,maxZ do
            for ix = minX,maxX do
                local left, top = ix*size-edge, iz*size-edge
                local dx = math.max(0,left-x,x-math.min(left+size,edge))
                local dz = math.max(0,top-z,z-math.min(top+size,edge))
                local distance = dx*dx + dz*dz
                if distance < radius*radius then
                    local id = tileID(ix,iz,grass)
                    local stamp = grass and falloffSupported and focusKey or true
                    wanted[id] = true
                    if loaded[id] ~= stamp then
                        if not loaded[id] then reportStreaming = true end
                        local priority = id == floorTile and -1 or (grass and (1 + distance*.06) or distance)
                        pending[#pending+1] = {id=id,x=ix,z=iz,size=size,grass=grass,priority=priority,stamp=stamp}
                    end
                end
            end
        end
    end
    add(tile,terrainRadius,false)
    add(bladeTile,detailRadius,true)
    for id in pairs(loaded) do
        if not wanted[id] then retired[#retired+1] = id end
    end
    table.sort(pending, function(a,b)
        if a.priority == b.priority then return a.id < b.id end
        return a.priority < b.priority
    end)
end

local function generate(job)
    local x, z = job.x * job.size - edge, job.z * job.size - edge
    local width, depth = math.min(job.size, edge - x), math.min(job.size, edge - z)
    local cols, rows = width / step + 1, depth / step + 1
    local heights = heightSamples[job.id]
    if not heights then
        heights = {}
        for j=0,rows-1 do
            for i=0,cols-1 do heights[#heights+1] = height(x+i*step,z+j*step) end
        end
        heightSamples[job.id] = heights
    end
    local grid = {
        x=x-offsetX, z=z-offsetZ, columns=math.floor(cols), rows=math.floor(rows), step=step, heights=heights,
        seed=(seed ~ (job.x * 73856093) ~ (job.z * 19349663)) & 0xffffffff,
    }
    local boxes
    if job.grass then
        grid.collision = false
        grid.scatter_texture = "textures/blade.png"
        grid.scatter_density = density
        grid.scatter_shadows = true
        if falloffSupported then
            grid.scatter_falloff = {
                x=focusX-offsetX, z=focusZ-offsetZ, transition=transition, bands=densityBands,
            }
        end
    else
        grid.texture, grid.texture_repeat = "textures/grass.png", 8
        if coverSupported then grid.ground_cover_density = groundCover end
        -- The midday sun is higher than any terrain slope. Keep the ground
        -- as a receiver and omit false self-shadowing from the coarse mesh.
        grid.cast_shadows = false
        -- Collision walls only around the edge of the entire 100 km² map.
        boxes = {}
        if x == -edge or x + width == edge then
            boxes[#boxes+1] = {x=(x == -edge and x-.2 or x+width+.2)-offsetX, y=13, z=z+depth/2-offsetZ, sx=.4, sy=64, sz=depth}
        end
        if z == -edge or z + depth == edge then
            boxes[#boxes+1] = {x=x+width/2-offsetX, y=13, z=(z == -edge and z-.2 or z+depth+.2)-offsetZ, sx=width, sy=64, sz=.4}
        end
    end
    assert(nc.world.set_region{id=job.id,heightfield=grid,boxes=boxes})
    if not loaded[job.id] then loadedCount = loadedCount + 1 end
    loaded[job.id] = job.stamp
end

local function save()
    if not running or not canSave then return end
    assert(nc.files.write("origin.txt", string.format("meadow-v1 %d %d\n",offsetX,offsetZ)))
end

return {
    on_load = function()
        if session.world_preset ~= "rolling_meadow.meadow" then return end
        assert(nc.world.heightfield_version == 1)
        canSave = nc.files.root() ~= nil
        if canSave and session.restored then
            local text = nc.files.read("origin.txt")
            local a,b
            if text then a,b = text:match("^meadow%-v1 (%-?%d+) (%-?%d+)") end
            a,b = tonumber(a), tonumber(b)
            if a and b and math.abs(a) <= edge and math.abs(b) <= edge then offsetX,offsetZ=a,b end
        end
        assert(nc.world.set_environment{
            replace_room=true, sky=true, sun_preset=1, clouds=true,
            coordinate_x=offsetX, coordinate_z=offsetZ,
            view_distance=drawDistance, shadow_follow_radius=24, sun_fill_falloff=false,
            ambient=assert(nc.settings.get("ambient")), fog_r=.59, fog_g=.75, fog_b=.86, fog_start=drawDistance * (235/320), fog_end=drawDistance,
        })
        local feet = nc.player.get_state().feet
        local x,z = 0,0
        if session.restored then
            x,z = math.max(-edge+.6,math.min(edge-.6, feet.x+offsetX)), math.max(-edge+.6,math.min(edge-.6, feet.z+offsetZ))
        end
        rebuild(snapped(x),snapped(z),x,z)
        generate(pending[1]); nextJob=2
        if not session.restored or math.abs(x-feet.x-offsetX)>.01 or math.abs(z-feet.z-offsetZ)>.01 or
            feet.y < sampledHeight(x,z)-.1 then
            assert(nc.player.teleport(x-offsetX,sampledHeight(x,z)+.025,z-offsetZ))
        end
        running = true
        print("[MEADOW] area=100000000 chunk=16 reach="..renderChunks.." density="..string.format("%.1f distant_cover=%.2f",density*7,groundCover))
    end,
    on_update = function()
        if not running then return end
        local feet = nc.player.get_state().feet
        local x,z = feet.x+offsetX, feet.z+offsetZ
        if math.abs(x)>=edge or math.abs(z)>=edge or feet.y < -12 then
            x,z=math.max(-edge+1,math.min(edge-1,x)),math.max(-edge+1,math.min(edge-1,z))
            assert(nc.player.teleport(x-offsetX,sampledHeight(x,z)+.04,z-offsetZ))
        end
        local dx = math.abs(feet.x) > 255 and math.floor((feet.x+128)/256)*256 or 0
        local dz = math.abs(feet.z) > 255 and math.floor((feet.z+128)/256)*256 or 0
        if dx ~= 0 or dz ~= 0 then
            if nc.world.shift_origin(dx,0,dz) then offsetX,offsetZ=offsetX+dx,offsetZ+dz end
        end
        local targetX, targetZ = snapped(x), snapped(z)
        if focusX ~= targetX or focusZ ~= targetZ then rebuild(targetX,targetZ,x,z) end
        if nextJob > #pending and nextRetire > #retired then return end
        -- A terrain tile is cheaper than detailed grass. Spend the same work
        -- budget whether the queue contains new tiles or grass refreshes.
        local budget, retiredThisUpdate = 5, 0
        while budget > 0 do
            local job = pending[nextJob]
            local needsRoom = job and not loaded[job.id] and loadedCount >= regionBudget
            if needsRoom or not job then
                local id = retired[nextRetire]
                if not id or retiredThisUpdate == 2 then break end
                assert(nc.world.remove_region(id))
                loaded[id], heightSamples[id] = nil, nil
                loadedCount, nextRetire = loadedCount - 1, nextRetire + 1
                retiredThisUpdate = retiredThisUpdate + 1
                budget = budget - 2
            else
                local cost = job.grass and 3 or 1
                if budget < cost then break end
                generate(job)
                nextJob = nextJob + 1
                budget = budget - cost
            end
        end
        if reportStreaming and nextJob > #pending and nextRetire > #retired then
            print("[MEADOW] streamed="..tostring(nextJob-1))
        end
    end,
    on_save = save,
}
