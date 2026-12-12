local seated,punchReady=0,0
local grabRequest=0
local damagedCells,damageOrder={},{}
local function noise(p,loudness)noiseEvents[#noiseEvents+1]={x=p.x,y=p.y,z=p.z,power=loudness,untilTime=clock+3};if #noiseEvents>12 then table.remove(noiseEvents,1)end end
assert(nc.workspace.register_interaction("furniture"))
local previousEnter,previousLeave=enter,leave
enter=function()
    previousEnter();if not active then return end
    nc.workspace.activate_interaction("furniture")
    local at=localPoint(entry)
    for i=1,4 do local id=nc.spawn(i%2==0 and "stoolchair.stool"or "stoolchair.chair",at.x+(i%2==0 and -2 or 2),at.y-.01,at.z-i*1.3);if id then props[id]={kind=i%2==0 and "stool"or "chair",born=clock}end end
end
leave=function()
    if saveWorld then saveWorld(false)end
    nc.player.anchor(0);seated=0;nc.workspace.activate_interaction("");nc.workspace.drop();previousLeave()
end
local function hitNow()if nc.workspace.get_state().active then return nc.workspace.cursor_hit()else return nc.world.raycast(3)end end
local function fragments(p)
    nc.ui.effect("sparks",p.x,p.y+.4,p.z,.38,.28,.13)
    noise(p,10);nc.ui.sound("audio/break.wav",.22)
end
assert(nc.events.on("action:interact",function(e)
    if not active or e.data.phase~="pressed"or nc.workspace.get_state().active then return end
    if seated~=0 then if nc.player.anchor(0)then seated=0 else note("There is no safe place to stand.")end;return end
    local hit=hitNow();if not hit or not hit.hit then return end
    local id=hit.entity
    if not id or id==0 then id=detach(hit,"seat")end
    if id and props[id]then
        if nc.player.anchor(id,0,.68,0,.95)then seated=id;props[id].quietUntil=clock+8 else note("This seat is not stable or player control is busy.")end
    end
end))
assert(nc.events.on("workspace:key",function(e)
    if not active or e.data.window~=""or e.data.key~=69 or not e.data.down then return end
    grabRequest=grabRequest+1
    if nc.workspace.get_state().held~=0 then nc.workspace.drop();return end
    local hit=nc.workspace.cursor_hit();if not hit or not hit.hit then return end
    local id=hit.entity;if not id or id==0 then id=detach(hit,"grab",grabRequest)end
    if id then nc.workspace.grab(id);local p=nc.get_entity(id);if p then noise(p.position,4)end end
end))
assert(nc.events.on("workspace:mode",function(e)
    if not e.data.active then grabRequest=grabRequest+1 end
end))
assert(nc.events.on("action:use",function(e)
    if not active or e.data.phase~="pressed"or clock<punchReady then return end;punchReady=clock+.32
    local hit=hitNow();if not hit or not hit.hit then return end
    local id=hit.entity
    if id and id~=0 and props[id]then
        local body=nc.get_entity(id);if body then fragments(body.position);nc.damage_entity(id,35);if seated==id and not nc.get_entity(id)then nc.player.anchor(0);seated=0 end end
    else
        local x,y,z=cellAt(hit);local k=cellkey(x,y,z);serial=serial+1
        -- Two blows loosen a wall cell; the resulting prop remains physical.
        local damage=damagedCells[k]or 0
        if not damagedCells[k]then damageOrder[#damageOrder+1]=k;if #damageOrder>64 then damagedCells[table.remove(damageOrder,1)]=nil end end
        damagedCells[k]=damage+1
        if damage>=1 then local spawned=detach(hit,"strike");if spawned then nc.damage_entity(spawned,35)end end
        fragments(hit.position)
    end
end))
assert(nc.events.on("entity:removed",function(e)
    local item=props[e.removed_id];if not item then return end
    item.state="Dead";item.alive=false
    announce("furniture_removed",{entity=e.removed_id,kind=item.kind})
    if seated==e.removed_id then nc.player.anchor(0);seated=0 end
    props[e.removed_id]=nil
end))
interactionTick=function(dt)
    if seated~=0 and not nc.get_entity(seated)then nc.player.anchor(0);seated=0 end
    for i=#noiseEvents,1,-1 do if noiseEvents[i].untilTime<clock then table.remove(noiseEvents,i)end end
end
