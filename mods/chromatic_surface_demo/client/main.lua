local palette = {
  {"red", {.64,.09,.07}}, {"orange", {.68,.27,.055}},
  {"yellow", {.65,.55,.07}}, {"green", {.08,.52,.12}},
  {"cyan", {.06,.44,.5}}, {"blue", {.06,.14,.62}},
  {"violet", {.36,.08,.52}}, {"neutral", {.32,.32,.32}}
}
for _, sample in ipairs(palette) do
 assert(nc.materials.register{
  id="chromatic_surface_demo:"..sample[1], version=1,
  physics={density=2400, friction=.65, restitution=0},
  visual={base_color=sample[2], roughness=.8, metallic=0,
          surface_resource="materials/sample.json"},
  metadata={description="Chromatic SDK surface with PBR GI fallback"}
 })
end
return {on_start=function()
 if nc.session.get_state().restored then return end
 for i,sample in ipairs(palette) do
  local id=assert(nc.spawn("chromatic_surface_demo.sample",(i-4.5)*1.75,.75,-3))
  assert(nc.entity.set_material(id,"chromatic_surface_demo:"..sample[1]))
 end
end}
