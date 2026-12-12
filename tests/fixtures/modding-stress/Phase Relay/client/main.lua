local payload, count = nil, 0
local journal = "phase.txt"
local light, dense = "phase_relay:light", "phase_relay:dense"
assert(nc.materials.register({id=light,physics={density=400},visual={base_color={0.1,0.8,0.5}}}))
assert(nc.materials.register({id=dense,physics={density=2400},visual={base_color={0.85,0.22,0.06}}}))

local action = assert(nc.input.register_action("shift_phase",{default_key="Y"}))
assert(nc.events.declare("phase",{public=true}))
assert(nc.events.on("entity:spawn",function(event)
    if event.data.restored and event.data.prefab_id=="phase_relay.payload" then payload=event.entity end
end))
assert(nc.events.on(action,function(event)
    if event.data.phase~="pressed" or not payload then return end
    count=count+1
    local heavy=count%2==1
    local mass=heavy and 300 or 50
    assert(nc.entity.set_material(payload,heavy and dense or light))
    assert(nc.set_position(payload,heavy and 2 or -2,0.7,-2))
    assert(nc.set_velocity(payload,0,0,0))
    assert(nc.apply_impulse(payload,0,50,0))
    local body=assert(nc.physics.get_body(payload))
    assert(math.abs(body.mass-mass)<0.01,"phase mass differs from density × volume")
    assert(math.abs(body.velocity.y-50/mass)<0.01,"impulse did not use the new mass")
    assert(nc.files.write(journal,tostring(count)))
    assert(nc.events.emit("custom:phase",{id=payload,count=count,mass=mass}))
    print(string.format("PHASE count=%d id=%d mass=%.0f vy=%.3f",count,payload,body.mass,body.velocity.y))
end))

return {on_start=function()
    local session=nc.session.get_state()
    if session and session.restored then
        local saved=nc.files.read(journal)
        count=tonumber(saved) or 0
        return
    end
    assert(nc.spawn("phase_relay.pad",-2,0.08,-2))
    assert(nc.spawn("phase_relay.pad",2,0.08,-2))
    payload=assert(nc.physics.create_body({prefab="phase_relay.payload",position={-2,0.7,-2},material=light}))
end}
