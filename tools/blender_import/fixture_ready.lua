local crate = assert(api.find("Weighted crate"))
local state = assert(api.state("Weighted crate"))
assert(state.dynamic and math.abs(state.mass-12.5)<0.01, "wrong imported dynamic mass")
local capsule = assert(api.state("Capsule body"))
assert(capsule.dynamic and math.abs(capsule.mass-8)<0.01, "wrong imported capsule mass")
local clone = assert(api.instantiate("Weighted crate", -1.9, 1.25, 0.6))
assert(nc.set_position(clone,-1.8,1.4,0.65))
assert(math.abs(nc.get_entity(clone).position.x+1.8)<0.01)
assert(nc.remove(clone))
assert(crate ~= clone)
assert(api.status() == "ready")
local floor = nc.world.raycast_from(0, 0.65, 1.5, 0, -1, 0, 2)
assert(floor and math.abs(floor.position.y)<0.05, "floor collision missing")
local kinds = {}
for _, light in ipairs(nc.lighting.list()) do
    local desc = assert(nc.lighting.get(light)).properties
    kinds[desc.kind] = desc
end
assert(kinds.point and kinds.spot and kinds.directional)
assert(kinds.spot.outer_cone>kinds.spot.inner_cone and kinds.spot.direction_y<-.6)
assert(nc.camera.set_mode{experimental_version=0, mode="fixed", body_control=false})
print("[BLENDER_FIXTURE] runtime transform, Jolt floor and Lua lifecycle PASS")
