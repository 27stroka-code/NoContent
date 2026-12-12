-- The generated table above belongs to this mod's Lua state.
local ids, lights, regions = {}, {}, {}
local environment, active = false, false
local job
local origin = imported.origin or {0,0,0}
local lightingProfileActive = false
local removal
local model_by_name = {}
for _, object in ipairs(imported.objects) do
    model_by_name[object.key] = object
    if not model_by_name[object.trail] then model_by_name[object.trail] = object end
    if not model_by_name[object.name] then model_by_name[object.name] = object end
end

local function expect(value, reason, item)
    if not value or value == 0 then error("Blender import " .. item .. ": " .. tostring(reason)) end
    return value
end

local api = {}
function api.find(name)
    local object = model_by_name[name]
    return object and ids[object.key]
end

function api.instantiate(name, x, y, z)
    local object = model_by_name[name]
    if not object or not object.prefab then return nil, "unknown_model" end
    if object.surface then return nil, "map_surface_cannot_be_instantiated" end
    if x == nil then
        x, y, z = object.position[1]+origin[1], object.position[2]+origin[2], object.position[3]+origin[3]
    end
    return nc.spawn(object.prefab, x, y, z)
end

function api.state(name)
    local id = api.find(name)
    if not id then return nil, "unknown_object" end
    return nc.get_entity(id)
end

function api.describe(name)
    local object = model_by_name[name]
    return object and object.metadata
end

function api.move(name, x, y, z)
    local object = model_by_name[name]
    local id = api.find(name)
    if not id then return nil, "unknown_object" end
    if object.surface then return nil, "static_map_surface" end
    return nc.set_position(id, x, y, z)
end

function api.remove(name)
    local object = model_by_name[name]
    local id = api.find(name)
    if not id then return nil, "unknown_object" end
    if object.surface then return nil, "static_map_surface" end
    local ok, reason = nc.remove(id)
    if ok then ids[object.key] = nil end
    return ok, reason
end

function api.status()
    return removal and "unloading" or active and "ready" or job and "loading" or "unloaded"
end

-- Remove generated entities already present in a session before rebuilding the
-- layout. Preserve live body positions on restore using their persisted IDs.
local function restore_ids()
    local result = {}
    if not nc.session.get_state().restored then return result end
    local stored = nc.files.read("blender_import_ids.txt")
    if type(stored) ~= "string" then return result end
    for key, id in stored:gmatch("([a-z0-9_]+)=(%d+)\n") do
        result[key] = tonumber(id)
    end
    return result
end

local function persist_ids()
    local list = {}
    if imported.embedded then
        list[1] = string.format("origin=%.9g %.9g %.9g\n",table.unpack(origin))
    end
    for _, object in ipairs(imported.objects) do
        local id = ids[object.key]
        if id then list[#list+1] = object.key .. "=" .. id .. "\n" end
    end
    expect(nc.files.write("blender_import_ids.txt", table.concat(list)), "session ids", "save")
end

local function spawn_one(object)
    local id = job.saved[object.key]
    if id then
        local state = nc.get_entity(id)
        if state and state.prefabId == object.prefab then ids[object.key] = id; return end
    end
    local x, y, z = table.unpack(object.position)
    local fresh, reason = nc.spawn(object.prefab, x+origin[1], y+origin[2], z+origin[3])
    ids[object.key] = expect(fresh, reason, object.name)
end

local function install_region(region)
    local positioned = region
    if imported.embedded then
        positioned = {id=region.id, triangles={}}
        for i, triangle in ipairs(region.triangles) do
            local translated = {}
            for component, value in ipairs(triangle) do
                translated[component] = value+origin[(component-1)%3+1]
            end
            positioned.triangles[i] = translated
        end
    end
    local ok, reason = nc.world.set_region(positioned)
    expect(ok, reason, region.id)
    regions[#regions+1] = region.id
end

local function install_light(light)
    local properties = {}
    for key, value in pairs(light.properties) do properties[key] = value end
    properties.x, properties.y, properties.z = properties.x+origin[1], properties.y+origin[2], properties.z+origin[3]
    -- The scene recreates these lights on restore, along with its static regions.
    properties.persistent = false
    local handle, reason = nc.lighting.create(light.key, properties)
    lights[#lights+1] = expect(handle, reason, light.key)
end

local queues = {
    {imported.regions, install_region},
    {imported.objects, spawn_one},
    {imported.lights, install_light},
}
local function apply_world_lighting()
    if not imported.world_profile then return end
    local current = nc.lighting.get_profile()
    if not current or not current.owned then
        print("[BLENDER_IMPORT] World lighting skipped because another map owns the lighting profile")
        return
    end
    local profile = current.properties or {experimental_version=0,units="legacy"}
    for key,value in pairs(imported.world_profile) do profile[key] = value end
    expect(nc.lighting.set_profile(profile), "world lighting", imported.name)
    lightingProfileActive = true
end

local function advance()
    if removal then
        for _ = 1, 24 do
            local id = next(ids)
            if id then nc.remove(ids[id]); ids[id]=nil
            elseif #lights>0 then nc.lighting.remove(table.remove(lights))
            elseif #regions>0 then nc.world.remove_region(table.remove(regions))
            else
                expect(nc.files.write("blender_import_ids.txt","off\n"), "session ids", "unload")
                removal=false
                return
            end
        end
        return
    end
    if not job then return end
    for _ = 1, 24 do
        local queue = queues[job.stage]
        local entry = queue and queue[1][job.index]
        if entry then
            queue[2](entry)
            job.index = job.index + 1
            if imported.embedded and job.stage==1 then return end
        elseif queue then
            job.stage, job.index = job.stage + 1, 1
        else
            if environment and imported.spawn and not nc.session.get_state().restored then
                local ok, reason = nc.player.teleport(table.unpack(imported.spawn))
                expect(ok, reason, "player spawn")
            end
            apply_world_lighting()
            if imported.persist then persist_ids() end
            active, job = true, nil
            print("[BLENDER_IMPORT] ready " .. imported.name .. " objects=" .. #imported.objects)
            if imported_ready then imported_ready(api) end
            return
        end
    end
end

local function saved_origin()
    if not nc.session.get_state().restored then return end
    local text = nc.files.read("blender_import_ids.txt")
    if type(text) ~= "string" then return end
    local x,y,z = text:match("^origin=(%S+) (%S+) (%S+)\n")
    return tonumber(x),tonumber(y),tonumber(z)
end

function api.load()
    if removal then return nil,"scene_unloading" end
    if active or job then return true end
    if imported.replace_room then
        local ok, reason = nc.world.set_environment{replace_room=true, ambient=imported.ambient}
        expect(ok, reason, imported.name)
        environment = true
    end
    job = {stage=1, index=1, saved=imported.persist and restore_ids() or {}}
    advance()
    return true
end

function api.load_at(x,y,z)
    if not imported.embedded then return nil,"scene_insertion_only" end
    if removal then return nil,"scene_unloading" end
    if active or job then return nil,"scene_already_loaded" end
    local function coordinate(value)
        return type(value)=="number" and math.abs(value)<=1000
    end
    if not coordinate(x) or not coordinate(y) or not coordinate(z) then return nil,"invalid_scene_offset" end
    local offset = {x,y,z}
    for axis=1,3 do
        if imported.bounds[1][axis]+offset[axis]<-1000
            or imported.bounds[2][axis]+offset[axis]>(axis==2 and 4096 or 1000) then
            return nil,"scene_outside_world"
        end
    end
    origin = offset
    return api.load()
end

function api.unload()
    job = nil
    if imported.embedded then
        if removal then return end
        active, removal = false, true
        if lightingProfileActive then nc.lighting.reset_profile(); lightingProfileActive = false end
        advance()
        return
    end
    for _, id in pairs(ids) do nc.remove(id) end
    for _, handle in ipairs(lights) do nc.lighting.remove(handle) end
    for _, id in ipairs(regions) do nc.world.remove_region(id) end
    if environment then nc.world.reset_environment() end
    if lightingProfileActive then nc.lighting.reset_profile(); lightingProfileActive = false end
    ids, lights, regions, environment, active = {}, {}, {}, false, false
end

return {
    imported = api,
    on_update = advance,
    on_start = function()
        if imported.embedded then
            expect(nc.workspace.tool{id="blender_scene",title=imported.name,icon="3D"}, "workspace", imported.name)
            expect(nc.events.on("workspace:tool",function(event)
                if event.data.tool~="blender_scene" or removal then return end
                if active or job then api.unload() else api.load() end
            end), "input", imported.name)
            local x,y,z = saved_origin()
            if x and y and z then expect(api.load_at(x,y,z), "saved scene", imported.name) end
        elseif imported.preset and nc.session.get_state().world_preset == imported.preset then
            api.load()
        elseif not imported.preset and imported_ready then
            imported_ready(api)
        end
    end,
    on_save = function()
        if imported.embedded and (active or job or removal) then persist_ids() end
    end,
    on_unload = function()
        -- The engine removes owner-scoped entities, lights and regions here.
    end,
}
