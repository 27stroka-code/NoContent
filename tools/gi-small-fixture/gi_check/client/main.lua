local moving, elapsed, phase = nil, 0, 0
local dynamic = false
local details = {}
local function place(prefab,x,y,z)
    local entity=assert(nc.spawn(prefab,x,y,z))
    details[#details+1]=entity
    return entity
end
assert(nc.input.register_action("dynamic_gi",{default_key="T"}))
assert(nc.events.on("action:dynamic_gi",function(e) if e.data.phase=="pressed" then dynamic=true end end))

return {
    on_load=function()
        local b=nc.player.get_state().bounds
        assert(nc.spawn("gi_check.panel",-b.x+2,1.5,0))
        local x,z=b.x*.65,b.z*.72
        place("gi_check.red", x-2.20,.11,z-3.50)
        place("gi_check.teal",x-1.64,.08,z-3.62)
        place("gi_check.green",x-1.92,.04,z-3.94)
        place("gi_check.red", b.x-.22,.11,-b.z+.22)
        assert(nc.materials.register{id="gi_check:cyan_emitter",visual={
            color_space="linear",base_color={.2,.5,.58},roughness=.8,
            emissive_color={.05,.7,1},emissive_strength=16}})
        local lamp=place("gi_check.emitter",x-1.92,.57,z-3.40)
        assert(nc.entity.set_material(lamp,"gi_check:cyan_emitter"))
        moving=lamp
        print("GI_LUA panel_spawn")
    end,
    on_update=function(dt)
        if not dynamic then return end
        elapsed=elapsed+dt
        if phase==0 and elapsed>7 then
            local b=nc.player.get_state().bounds
            assert(nc.set_position(moving,b.x*.65-1.28,.57,b.z*.72-3.85))
            phase=1
            print("GI_SMALL moved")
        elseif phase==1 and elapsed>11 then
            for _,entity in ipairs(details) do assert(nc.remove(entity)) end
            phase=2
            print("GI_SMALL removed")
        end
    end
}
