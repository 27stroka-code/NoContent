-- A regular mod: no direct renderer access and no automatic world/profile changes.
local handles = {}
local profileInitialized = false
return {
    on_start = function()
        assert(nc.lighting.experimental_version == 0)
        for i = 1, 3 do
            handles[i] = assert(nc.lighting.create("lamp_" .. i, {
                experimental_version = 0, units = "legacy", kind = "point",
                x = (i - 2) * 3, y = 2, z = 0,
                r = i == 1 and 1 or 0.4,
                g = i == 2 and 1 or 0.4,
                b = i == 3 and 1 or 0.4,
                intensity = 45, range = 8, priority = 1,
                enabled = true, shadows = true, gi = true, persistent = true
            }))
        end
    end,
    -- Standard rooms must explicitly nominate this mod in session lighting.authority.
    -- Custom map owners get that authority from world_preset.
    on_update = function()
        if profileInitialized then return end
        local profile = nc.lighting.get_profile()
        if profile.owned and not profile.active then
            assert(nc.lighting.set_profile {
                experimental_version = 0, units = "legacy",
                ambient = 0.12, fog = false, sun_intensity = 0.8
            })
        end
        -- The example needs no continuous update once initialized.
        profileInitialized = true
    end,
    on_unload = function()
        for _, handle in ipairs(handles) do nc.lighting.remove(handle) end
        handles = {}
    end
}
