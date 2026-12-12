if nc.session.get_state().world_preset~='color_api_demo.studio' then return {} end
local C=nc.color
local clock,visualClock=0,0
local animated,light,free,ready
local pulse=assert(C.animation{colors={'#ff6045','#ed67c5','#53c9ec','#ff6045'},duration=9,loop=true,interpolation='oklab'})
local lampPulse=assert(C.animation{colors={'#ffb16b','#7faaff'},duration=5,loop=true,ping_pong=true,interpolation='linear'})
local function paint(name,color,emission)
 local id='color_api_demo:'..name
 assert(nc.materials.register{id=id,physics={density=1200,friction=.6},visual={base_color=assert(C.clamp(assert(C.to_linear(color)))),roughness=.55,metallic=0,emissive_color=emission or C.linear(0,0,0)}})
 return id
end
local function body(prefab,x,y,z,material)
 return assert(nc.physics.create_body{prefab='color_api_demo.'..prefab,position={x,y,z},material=material})
end
local function overview()
 assert(nc.camera.set_mode{experimental_version=0,mode='fixed',body_control=false,position={0,4.6,10},target={0,2.2,-2.5}})
 free=false
end
assert(nc.input.register_action('camera',{default_key='C',consume=true}))
assert(nc.events.on('action:camera',function(e)if e.data.phase=='pressed'then if free then overview()else free=true;assert(nc.camera.set_mode{experimental_version=0,mode='free',speed=6})end end end))
local function initialize()
  assert(nc.world.set_environment{replace_room=true,sky=false,ambient=.12,fog_start=80,fog_end=120,fog_r=.025,fog_g=.03,fog_b=.04})
  assert(nc.lighting.set_profile{experimental_version=0,units='legacy',hdr=true,exposure=.9,ambient=.12,ambient_r=1,ambient_g=1,ambient_b=1,sun_intensity=0})
  local architecture={
   {prefab='color_api_demo.floor',x=0,y=-.2,z=0,scale_x=24,scale_y=.4,scale_z=22,color={.12,.14,.18}},
   {prefab='color_api_demo.backdrop',x=0,y=3,z=-5.4,scale_x=23,scale_y=6,scale_z=.3,color={.07,.08,.11}},
   {prefab='color_api_demo.plinth',x=0,y=.12,z=.8,scale_x=14,scale_y=.24,scale_z=1.6,color={.19,.21,.25}}}
  -- Neutral plinths and a recessed display wall frame the samples, without mandatory GI.
  assert(nc.world.set_region{id='architecture',instances=architecture,boxes={{x=0,y=-.2,z=0,sx=24,sy=.4,sz=22},{x=0,y=3,z=-5.4,sx=23,sy=6,sz=.3}}})
  assert(nc.lighting.create('key',{experimental_version=0,units='cd',x=0,y=6,z=3,intensity=260,range=28,r=1,g=1,b=1,gi=false}))
  assert(nc.lighting.create('rim',{experimental_version=0,units='cd',x=-7,y=5,z=-1,intensity=160,range=14,r=1,g=1,b=1,gi=false}))
  for i=0,11 do
   local angle=i*math.pi/6
   body('orb',-6.4+2.15*math.cos(angle),2.75+2.15*math.sin(angle),-3.4,paint('hue_'..i,C.hsv(i*30,.85,.95)))
  end
  for row,space in ipairs({'srgb','linear','oklab'})do
   local g=assert(C.gradient{space=space,stops={{0,'#ff7a3d'},{.5,'#e84c88'},{1,'#372b80'}}})
   for col=0,8 do body('panel',-1.8+col*.9,4.65-(row-1)*1.2,-4.8,paint('gradient_'..row..'_'..col,assert(g:sample(col/8))))end
  end
  for i,t in ipairs({1800,3200,4500,6500,10000})do
   local color=assert(C.temperature(t));body('orb',-5+(i-1)*2.5,.75,.8,paint('kelvin_'..i,color,C.linear(color.x*.25,color.y*.25,color.z*.25)))
  end
  for i,strength in ipairs({1,4,16})do body('panel',8.4,1.25+(i-1)*1.55,-3.5,paint('hdr_'..i,C.hex('#24142e'),C.linear(.75*strength,.22*strength,strength)))end
  animated=body('orb',-3,1,3.8,paint('animated',C.hex('#ff6045')))
  body('orb',3,1,3.8,paint('lamp_target',C.hex('#eeeeee')))
  light=assert(nc.lighting.create('animated',{experimental_version=0,units='cd',x=3,y=2.4,z=5.6,intensity=100,range=3.2,gi=false}))
  assert(nc.lighting.set_color(light,assert(lampPulse:sample(0))))
  assert(nc.ui.hud('ui/hud.json'));overview();ready=true
end
local restored,nextBody
return {
 on_start=function()
  restored=nc.physics.get_snapshot().bodies;nextBody=1
 end,
 on_update=function(dt)
  if not ready then
   if nextBody<=#restored then
    local last=math.min(nextBody+15,#restored)
    for i=nextBody,last do assert(nc.remove(restored[i].entity))end
    nextBody=last+1;return
   end
   initialize();restored=nil;return
  end
  clock=clock+dt;visualClock=visualClock+dt
  -- Only applying scene changes is paced; Color API itself has no update rate limit.
  if visualClock>=1/30 then
   visualClock=0
   assert(nc.entity.set_material_overrides(animated,{visual={base_color=assert(C.clamp(assert(C.to_linear(assert(pulse:sample(clock))))))}}))
   assert(nc.lighting.set_color(light,assert(lampPulse:sample(clock))))
  end
 end
}
