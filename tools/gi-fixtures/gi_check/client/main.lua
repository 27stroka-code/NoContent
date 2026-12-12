local panel, block, time, phase = nil, nil, 0, 0
local dynamic = false
assert(nc.input.register_action("dynamic_gi", {default_key="T"}))
assert(nc.events.on("action:dynamic_gi", function(e)
    if e.data.phase=="pressed" then dynamic=true end
end))
return {
 on_load=function()
    local bounds=nc.player.get_state().bounds
    panel=assert(nc.spawn("gi_check.panel",-bounds.x+2,1.5,0))
    print("GI_LUA panel_spawn")
 end,
 on_update=function(dt)
    time=time+dt
    if not dynamic then return end
    if phase==0 and time>2 then block=assert(nc.spawn("gi_check.block",0,1.5,-1));phase=1;print("GI_LUA spawn")
    elseif phase==1 and time>4 then assert(nc.set_position(block,3,1.5,-1));phase=2;print("GI_LUA move")
    elseif phase==2 and time>6 then assert(nc.set_color(block,0.05,0.1,1));assert(nc.world.set_light("test",0,2,0,0.1,0.2,1,90,20));phase=3;print("GI_LUA material_light_blue")
    elseif phase==3 and time>8 then assert(nc.world.set_light("test",1,2,0,1,0.05,0.05,180,20));phase=4;print("GI_LUA light_red")
    elseif phase==4 and time>10 then assert(nc.world.remove_light("test"));assert(nc.remove(block));phase=5;print("GI_LUA remove") end
 end,
 on_unload=function() end
}
