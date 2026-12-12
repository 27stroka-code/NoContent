if nc.session.get_state().world_preset~='physics_contact_lab.lab' then return {} end
local cases={{f=.5,e=0,speed=8},{f=.5,e=1,speed=8},{f=1,e=0,speed=8},{f=1,e=1,speed=8},{f=1,e=0,speed=-4,breakForce=1000,rest=2.4,delayed=true},{f=1,e=0,speed=-4,breakForce=1000,motion=.75,rest=2.4,delayed=true}}
local variant,phase=1,'ready'
local load,joint,started,free,clock,visual= nil,nil,false,false,0,0
local sample,launchTick
local function line(i,text)assert(nc.ui.widget('line_'..i,text,1,.94,.96,1,1))end
local function camera()
 free=false;assert(nc.camera.set_mode{experimental_version=0,mode='fixed',body_control=false,position={1.8,3.3,7},target={-1.6,2,0}})
end
local function connect(anchor)
 return assert(nc.physics.create_joint{type='spring',a=anchor,b=load,minimum=cases[variant].rest or 3,maximum=cases[variant].rest or 3,frequency=cases[variant].f,damping=.05,break_force=cases[variant].breakForce or 0,break_motion_fraction=cases[variant].motion or 0})
end
local anchor
local function reset()
 for _,j in ipairs(nc.physics.get_joints())do assert(nc.physics.remove_joint(j.handle))end
 for _,b in ipairs(nc.physics.get_snapshot().bodies)do assert(nc.remove(b.entity))end
 anchor=assert(nc.physics.create_body{prefab='physics_contact_lab.anchor',position={-4,2,0},material='core:steel'})
 load=assert(nc.physics.create_body{prefab='physics_contact_lab.load',position={-1,2,0},material='physics_contact_lab:load_'..cases[variant].e})
 assert(nc.physics.add_model(load,'core:rigid_body',{gravity_factor=0,linear_damping=0,angular_damping=0,sleeping=false,ccd=true}))
 assert(nc.physics.add_model(load,'core:impact',{}))
 assert(nc.physics.create_body{prefab='physics_contact_lab.wall',position={.3,2,0},material='physics_contact_lab:wall'})
 if cases[variant].delayed then joint=nil else joint=connect(anchor)end
 phase='ready';sample=nil;launchTick=nil;clock=0;camera()
end
local function start()
 if not load then return end
 if phase=='ready' then
  if cases[variant].delayed then joint=connect(anchor)end
  launchTick=nc.physics.diagnostics().tick
  local body=assert(nc.physics.get_body(load));assert(nc.physics.apply_impulse(load,{body.mass*cases[variant].speed,0,0}));phase='running'
 else variant=variant%#cases+1;reset()end
end
assert(nc.input.register_action('next',{default_key='N',consume=true}))
assert(nc.input.register_action('reset',{default_key='R',consume=true}))
assert(nc.input.register_action('camera',{default_key='C',consume=true}))
assert(nc.events.on('action:next',function(e)if e.data.phase=='pressed'and started then start()end end))
assert(nc.events.on('action:reset',function(e)if e.data.phase=='pressed'and started then reset()end end))
assert(nc.events.on('action:camera',function(e)if e.data.phase=='pressed'and started then if free then camera()else free=true;assert(nc.camera.set_mode{experimental_version=0,mode='free',speed=5})end end end))
for i=1,#cases do
 local index=i;local action='case'..index
 assert(nc.input.register_action(action,{default_key=tostring(index),consume=true}))
 assert(nc.events.on('action:'..action,function(e)if e.data.phase=='pressed'and started then variant=index;reset()end end))
end
assert(nc.events.on('physics:result',function(e)
 local d=e.data
 if phase=='running'and not sample and d.tick>(launchTick or 0)and ((cases[variant].breakForce and d.kind=='joint_broken' and d.model==joint) or (not cases[variant].breakForce and d.kind=='impact_energy'and (d.joint_contact_partition_samples or 0)>0 and (d.joint_contact_remainder_samples or 0)>0)) then
  sample=d;phase='measured'
 end
end))
return {
 on_start=function()
  for _,e in ipairs({0,1})do
   local steel=assert(nc.materials.get('core:steel')).physics;steel.friction=0;steel.restitution=e
   assert(nc.materials.register{id='physics_contact_lab:load_'..e,physics=steel,visual={base_color={.35,.43,.54},metallic=.85,roughness=.3},metadata={source='core:steel'}})
  end
  local concrete=assert(nc.materials.get('core:concrete')).physics;concrete.friction=0;concrete.restitution=0
  assert(nc.materials.register{id='physics_contact_lab:wall',physics=concrete,visual={base_color={.58,.58,.57},roughness=.95},metadata={source='core:concrete'}})
  assert(nc.ui.hud('ui/hud.json'));reset();started=true
 end,
 on_update=function(dt)
  if not started then return end
  clock=clock+dt;visual=visual+dt
  if visual<.05 then return end;visual=0
  local body=nc.physics.get_body(load);if not body then return end
  local c=cases[variant]
  line(1,'SPRING CONTACT LAB / '..variant..' / '..phase)
  line(2,string.format('Steel %.1f kg | %.1f Hz | restitution %d | %.1f m/s',body.mass,c.f,c.e,c.speed))
  line(3,'N launch/next | 1-6 case | R reset | C camera | Q Inspector')
  line(4,string.format('Load x=%.3f m | vx=%.3f m/s',body.position.x,body.velocity.x))
  if sample and c.breakForce then
   line(5,string.format('Broken spring: retired store %.3f J (estimate)',sample.break_retired_potential))
   line(6,string.format('Unresolved loss %.3f J | added motion %.3f J',sample.break_unresolved_loss,sample.break_released_motion))
   line(7,string.format('Reaction %.1f N | threshold %.1f N | recoil status %.0f',sample.force,c.breakForce,sample.break_release_status))
   line(8,'No fracture allocation. The detached load continues under normal physics.')
  elseif sample then
   local loss=sample.kinetic_before+sample.potential_before-sample.kinetic_after-sample.potential_after
   line(5,string.format('Remainder / midpoint: %.2f / %.2f J',sample.joint_contact_remainder_work,sample.joint_contact_midpoint_work))
   line(6,string.format('Spring solver work / warm-start: %.2f / %.2f J',sample.joint_solver_warm_start_work+sample.joint_solver_velocity_work+sample.joint_solver_position_kinetic_work,sample.joint_solver_warm_start_work))
   line(7,string.format('Measured mechanical loss: %.3f J',loss))
   line(8,string.format('Damage allocation: %.3f J | limitation: %.0f',sample.damage_allocation,sample.energy_limitations))
  else line(5,c.delayed and 'N attaches the prestretched spring and starts its relaxing load.' or 'No measured contact yet. N launches the suspended load.');for i=6,8 do line(i,' ')end end
  line(9,'MEASURED JOINT WORK / remainder is not material fracture energy')
  -- Cosmetic coil follows the actual body. It adds no colliders or spring forces.
  local connected=false
  for _,j in ipairs(nc.physics.get_joints())do if j.handle==joint and not j.broken then connected=true;break end end
  if not connected then return end
  local previous={-4,2,0}
  for i=1,16 do
   local t=i/16;local radius=(i==16)and 0 or .12
   local point={-4+(body.position.x+4)*t,2+radius*math.sin(t*math.pi*8),radius*math.cos(t*math.pi*8)}
   local ok=nc.ui.beam(previous[1],previous[2],previous[3],point[1],point[2],point[3],.7,.8,.9,.025,.12)
   if not ok then break end;previous=point
  end
 end
}
