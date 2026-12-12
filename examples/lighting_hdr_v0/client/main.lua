local lamp
return {
    on_start = function()
        local state = assert(nc.lighting.get_profile())
        if not state.owned then
            print("HDR example needs explicit lighting.authority = lighting_hdr_v0")
            return
        end
        if not state.active then
            assert(nc.lighting.set_profile {
                experimental_version = 0, units = "legacy",
                hdr = true, exposure = 0.25,
                ambient = 0, fog = false, sun_intensity = 0
            })
        end
        lamp = assert(nc.lighting.create("reference_lamp", {
            experimental_version = 0, kind = "point", units = "cd",
            x = 0, y = 3, z = 0,
            r = 1, g = 1, b = 1,
            intensity = 120, range = 20,
            shadows = true, gi = true, persistent = true
        }))
    end,
    on_unload = function()
        if lamp then nc.lighting.remove(lamp) end
    end
}
