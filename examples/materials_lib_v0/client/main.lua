-- Definitions belong to this mod; all other samples use engine-provided definitions.
assert(nc.materials.register({
    id="materials_lib_v0:painted_wood", version=1,
    physics={density=650, friction=.55, restitution=.15, hardness=.35,
             breakable=true, fracture_resistance=.45, fracture_group="wood"},
    visual={base_color={.22,.48,.12}, roughness=.72,
            base_color_texture="textures/checker.png", normal_map="textures/normal.png"},
    metadata={purpose="Example: linear colours, mod textures, density-based mass"}
}))
return {on_start=function()
    if nc.session.get_state().restored then return end
    local samples={"core:concrete","materials_lib_v0:painted_wood","core:steel",
                   "core:glass","core:rubber","core:emissive_panel"}
    for index,material in ipairs(samples) do
        local id=assert(nc.spawn("materials_lib_v0.cube",(index-3.5)*1.35,.65,-2))
        assert(nc.entity.set_material(id,material))
    end
end}
