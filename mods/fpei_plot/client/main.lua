-- There is a Plot / FPEI. All apparatus motion is solved by Physics Lib/Jolt.
if nc.session.get_state().world_preset~='fpei_plot.auxiliary' then return {} end
local P=nc.physics
local ids,joints,cable,lights,jackets={},{},{},{},{}
local age,clock,humClock,saveClock=0,0,0,0
local connected,powered,unlocked,finished=false,false,false,false
local plugging,held,lowered,raising,moving=false,false,false,false,false
local target,contactSeen,dwell,captionTime=0,false,0,0
local caption,hidden='',false
local cameraIndex=1
local hudReady=false
local ready,bootPhase,bootWait=false,-1,2
local cleanupBodies,cleanupJoints={},{}
local cameras={
 {name='01 / CORRIDOR ENTRANCE',eye={1.9,2.9,-10.6},target={-.3,.7,-6.8}},
 {name='02 / POWER MODULE',eye={-3.8,3.3,-5.5},target={-1.5,1.2,-3.3}},
 {name='03 / COUNTERWEIGHT',eye={-4.5,3.1,-.6},target={2.1,1.7,4.9}},
 {name='04 / EXIT DOOR',eye={-3.5,3.5,6.5},target={.7,2,9.6}}
}
local function selectCamera(delta)
 cameraIndex=(cameraIndex-1+delta)%#cameras+1;local c=cameras[cameraIndex]
 assert(nc.camera.set_mode{experimental_version=0,mode='fixed',body_control=true,position=c.eye,target=c.target})
 if hudReady then assert(nc.ui.widget('feed','FPEI / CAMERA '..c.name..'   Q <  > E',1,.65,.77,.71,hidden and 0 or 1))end
end
local metric=false
local socket={-2.55,1.0,-4.98}
local controls={power={-1.9,0,-2.58},selector={1.4,0,2.0},hoist={1.4,0,4.4}}
local function clamp(x,a,b)return math.max(a,math.min(b,x))end
local function distance(a,b)return math.sqrt((a[1]-b[1])^2+(a[2]-b[2])^2+(a[3]-b[3])^2)end
local function xyz(p)return{p.x,p.y,p.z}end
local function body(name,prefab,pos,massGravity)
 local id=assert(P.create_body{prefab='fpei_plot.'..prefab,position=pos});ids[name]=id
 if massGravity~=nil then assert(P.add_model(id,'core:rigid_body',{gravity_factor=massGravity,linear_damping=.12,angular_damping=.25,ccd=true,sleeping=false}))end
 return id
end
local function joint(name,spec)joints[name]=assert(P.create_joint(spec));return joints[name]end
local function removeJoint(name)if joints[name]then assert(P.remove_joint(joints[name]));joints[name]=nil end end
local function sound(name,level)nc.ui.sound('sounds/'..name..'.wav',level or .6)end
local function say(s,t)caption=s;captionTime=t or 5 end
local function checkpoint()
 assert(nc.files.write('checkpoint.txt',(finished and '4' or unlocked and '3' or powered and '2' or connected and '1' or '0')..'\n'))
end
local function profile(on)
 assert(nc.lighting.set_profile{experimental_version=0,units='legacy',ambient=on and .085 or .03,ambient_r=.83,ambient_g=.91,ambient_b=1,sun_intensity=0,sun_r=1,sun_g=1,sun_b=1,hdr=true,exposure=.9})
end
local function lighting(on,initial)
 if initial then
  for i,p in ipairs({{-1.5,2.7,-7.5},{2.6,3,3.5},{0,4.9,-6},{0,5.6,1},{0,5.6,7},{0,5.4,15}})do
   local emergency=i<=2
   lights[i]=assert(nc.lighting.create('lamp'..i,{experimental_version=0,units='legacy',x=p[1],y=p[2],z=p[3],r=emergency and 1 or .83,g=emergency and .32 or .91,b=emergency and .08 or 1,intensity=emergency and 9 or 0,range=emergency and 7 or 13,priority=emergency and 1 or 2,enabled=true,shadows=i==4 or i==5,gi=true}))
  end
 end
 for i,h in ipairs(lights)do assert(nc.lighting.patch(h,{experimental_version=0,intensity=i<=2 and (on and (i==1 and 2 or 0)or 9)or(on and (i==6 and 85 or 115)or 0)}))end
 profile(on)
end
local function geometry(renderVisuals)
 local ins,boxes={},{}
 local function box(x,y,z,sx,sy,sz,kind,solid)
  ins[#ins+1]={prefab='fpei_plot.'..(kind or 'concrete'),x=x,y=y,z=z,scale_x=sx,scale_y=sy,scale_z=sz}
  if solid then boxes[#boxes+1]={x=x,y=y,z=z,sx=sx,sy=sy,sz=sz}end
 end
 box(0,-.25,4,12,.5,30,nil,true)
 box(-6.2,4,4,.4,8.5,30,nil,true);box(6.2,4,4,.4,8.5,30,nil,true)
 box(0,8.1,4,12.8,.4,30,nil,true);box(0,3,-11.2,12,6,.4,nil,true);box(0,4,19.2,12,8,.4,nil,true)
 -- Low technical entry, opening into the taller mechanism bay.
 box(-4,2.2,-8.4,4,4.4,5.2,nil,true);box(-5,2.2,-3.4,2,4.4,4.8,nil,true);box(4.7,2.2,-6,2.6,4.4,10,nil,true)
 box(0,4.5,-6,4,.25,10,'steel',true)
 for _,x in ipairs({-4,4})do box(x,4.0,8.6,4.5,8,.7,nil,true)end
 box(0,6.1,8.1,3.5,4,.16,'steel',true);box(0,6.1,9.0,3.5,4,.16,'steel',true)
 for _,x in ipairs({-1.85,1.85})do box(x,2.1,8.6,.3,4.2,.65,'dark',true);box(x,2.0,8.2,.09,4,.04,'yellow',false)end
 -- Overhead hoist rail and the actual fulcrum underneath the plate.
 box(3.6,5,3.5,.2,.25,4.6,'steel',false)
 for _,z in ipairs({1.1,5.6})do box(4.8,2.5,z,.2,5,.2,'steel',true);box(4.1,4.8,z,1.6,.2,.2,'steel',false)end
 box(3.6,.3,2.6,.45,.6,.55,'dark',true);box(3.6,.72,2.6,1.25,.12,.2,'steel',false)
 box(3.6,.025,3.2,2.2,.05,5.3,'dark',false)
 for i=0,9 do box(2.5,.055,.7+i*.5,.18,.025,.22,'yellow',false)end
 -- Modular cable trays, seams and narrow floor guides, not random clutter.
 for z=-10,18,3 do
  box(-5.9,3.6,z,.12,.18,2.7,'steel',false)
  box(5.9,3.6,z,.12,.18,2.7,'steel',false)
  if z>=0 then box(-5.65,3,z,.22,6,.3,'steel',false)end
 end
 for _,x in ipairs({-.95,.95})do box(x,.018,6,.055,.03,24,'yellow',false)end
 -- Socket, switch cabinet, two control plinths.
 box(-2.7,1.2,-4.3,.45,1.9,.6,'steel',true);box(-2.55,1,-4.65,.42,.4,.16,'dark',false)
 box(-2.2,.85,-2.2,.45,1.7,.6,'steel',true)
 for _,z in ipairs({2,4.4})do box(1.7,.6,z,.45,1.2,.5,'steel',true);box(1.5,1.24,z,.25,.08,.4,'yellow',false)end
 for _,p in ipairs({{0,4.25,-6},{0,6.3,1},{0,6.3,7},{0,6.3,15}})do box(p[1],p[2],p[3],2.0,.14,.35,'ivory',false);box(p[1],p[2]+.12,p[3],2.3,.12,.55,'dark',false)end
 -- View into the next transfer hall, with a repeating silhouette and service duct.
 for _,x in ipairs({-4,4})do for z=12,18,3 do box(x,3,z,.55,6,.7,'steel',true)end end
 box(0,6.2,16,7,.7,1.2,'dark',false)
 assert(nc.world.set_region{id='architecture',instances={},boxes=boxes})
 local signs={}
 local function sign(name,x,y,z,sx,sy)signs[#signs+1]={prefab='fpei_plot.'..name,x=x,y=y,z=z,scale_x=sx,scale_y=sy,scale_z=1}end
 sign('title',0,3.8,-10.7,2.5,.62);sign('power',-2.1,2.45,-3.8,1.6,.4)
 sign('selector',1.6,1.7,2.05,1.5,.38);sign('hoist',1.6,1.7,4.45,1.5,.38)
 sign('door_sign',0,4.15,8.18,2.6,.65);sign('next',0,3.1,18.9,3.5,.88)
 sign('near',4.95,1.6,2.6,.9,.23);sign('far',4.95,1.6,4.2,.9,.23)
 assert(nc.world.set_region{id='signs',instances={},boxes={}})
 if renderVisuals then
  body('architecture_visual','architecture_model',{0,0,0})
  body('signs_visual_a','signs_a_model',{0,0,0});body('signs_visual_b','signs_b_model',{0,0,0})
 end
end
local function makeRig(open)
 body('frame','anchor',{3.6,5,2.85})
 body('plate','plate',{3.6,1,2.6},1)
 joint('plate',{type='hinge',a=ids.frame,b=ids.plate,anchor_a={3.6,1,2.6},anchor_b={3.6,1,2.6},axis={1,0,0},minimum=-.04,maximum=.28,motor=true,motor_speed=0,motor_force=1200})
 body('carriage','carriage',{3.6,4.7,2.85},0)
 joint('carriage',{type='slider',a=ids.frame,b=ids.carriage,axis={0,0,1},minimum=0,maximum=1.35,motor=true,motor_speed=0,motor_force=20000})
 body('load','load',{3.6,2.9,2.85},1)
 joint('hoist',{type='slider',a=ids.carriage,b=ids.load,axis={0,1,0},minimum=-2.4,maximum=.1,motor=true,motor_speed=0,motor_force=12000})
 assert(P.add_model(ids.load,'core:impact',{}));assert(P.add_model(ids.plate,'core:impact',{}))
 body('doorframe','anchor',{2.6,7,8.6})
 body('door','door',{0,open and 5.6 or 1.8,8.6},1)
 joint('door',{type='slider',a=ids.doorframe,b=ids.door,axis={0,1,0},minimum=open and -3.8 or 0,maximum=open and .1 or 3.9,motor=true,motor_speed=0,motor_force=22000})
 if not open then joint('lock',{type='fixed',a=ids.doorframe,b=ids.door})end
 body('pin','pin',{1.45,1.3,8.05},0)
 joint('pin',{type='slider',a=ids.doorframe,b=ids.pin,axis={1,0,0},minimum=0,maximum=.4,motor=true,motor_speed=0,motor_force=2500})
 body('lever','lever',{-1.95,1.2,-2.59},0)
 joint('lever',{type='hinge',a=ids.frame,b=ids.lever,anchor_a={-1.95,1.2,-2.59},anchor_b={-1.95,1.2,-2.59},axis={1,0,0},minimum=-.7,maximum=.7,motor=true,motor_speed=0,motor_force=50})
end
local function makeCable(plugged)
 body('feed','anchor',{-1.8,.22,-10})
 local path={{-1.8,.18,-10},{.2,.18,-10},{1.7,.18,-9},{.7,.18,-7.8},{-1.4,.18,-8.2},{-.6,.16,-7.1}}
 if plugged then path={{-1.8,.18,-10},{-1.2,.18,-8.2},{-2,.18,-6},{socket[1],socket[2],socket[3]}}end
 local lengths,total={},0
 for i=2,#path do total=total+distance(path[i-1],path[i]);lengths[i-1]=total end
 local last=ids.feed
 for i=1,18 do
  local length=total*i/19;local seg=1
  while lengths[seg]<length do seg=seg+1 end
  local prev=seg==1 and 0 or lengths[seg-1];local t=(length-prev)/(lengths[seg]-prev)
  local pos={};for k=1,3 do pos[k]=path[seg][k]+(path[seg+1][k]-path[seg][k])*t end
  local id=body('cable'..i,'cable',pos,1);cable[#cable+1]=id
  joint('cable'..i,{type='distance',a=last,b=id,minimum=.49,maximum=.49,frequency=0});last=id
 end
 body('plug','plug',plugged and socket or {-.6,.16,-7.1},1)
 joint('cable_end',{type='distance',a=last,b=ids.plug,minimum=.49,maximum=.49,frequency=0})
 if plugged then joint('plug_lock',{type='fixed',a=ids.frame,b=ids.plug})end
end
local function resetApparatus()
 if unlocked then say('Проход уже открыт. R сбрасывает только нерешённый механизм.');return end
 target=0;lowered=false;raising=true;contactSeen=false;dwell=0
 say('Поднимаем груз. Затем выберите другое плечо и опустите его снова.')
end
local function near(p,where,r)return distance({p.feet.x,0,p.feet.z},where)<(r or 1.65)end
local function accessible(p,where,r)
 if not near(p,where,r)then return false end
 local dx,dy,dz=where[1]-p.eye.x,1.25-p.eye.y,where[3]-p.eye.z
 local len=math.sqrt(dx*dx+dy*dy+dz*dz)
 if len<.01 or len>2.4 or (dx*p.direction.x+dy*p.direction.y+dz*p.direction.z)/len<.45 then return false end
 local hit=nc.world.raycast_from(p.eye.x,p.eye.y,p.eye.z,dx/len,dy/len,dz/len,len,0)
 return hit and(not hit.hit or hit.distance>=len-.18)
end
local function availableControl(p)
 if not ready or p.cursor then return nil end
 if not powered and connected and accessible(p,controls.power,1.9)then return 'power' end
 if powered and not lowered and not raising and accessible(p,controls.selector,1.35)then return 'selector' end
 if powered and not moving and accessible(p,controls.hoist,1.5)then return 'hoist' end
end
local function interactionPrompt(p)
 if nc.ui.world_anchor_version~=1 then return end
 local selected=availableControl(p)
 for _,name in ipairs({'power','selector','hoist'})do
  local alpha=not hidden and selected==name and 1 or 0
  assert(nc.ui.widget('key_'..name,'',1,1,1,1,alpha))
  assert(nc.ui.widget('key_'..name..'_glyph','F',1,0,0,0,alpha))
 end
end
local function interact()
 if not ready then return end
 local p=nc.player.get_state();if not p or p.cursor then return end
 if accessible(p,controls.power,1.9)then
  if not connected then say('Сначала подключите тяжёлый кабель к силовому модулю.');return end
  if not powered then powered=true;lighting(true,false);sound('power',.7);say('Питание восстановлено. Дверь удерживает механический замок.',6);checkpoint();print('FPEI POWER ON')end
 elseif powered and accessible(p,controls.selector,1.35)then
  if lowered or raising then say('Сначала поднимите груз на лебёдке.');return end
  target=target==0 and 1.35 or 0;moving=true;sound('motor',.45);say(target>0 and 'Подвес движется к длинному плечу II.'or'Подвес движется к короткому плечу I.')
 elseif powered and accessible(p,controls.hoist,1.5)then
  if moving then say('Дождитесь остановки каретки.');return end
  if not lowered then lowered=true;raising=false;contactSeen=false;dwell=0;sound('lock',.55);say('Груз опускается под собственным весом.');print('FPEI LOWER position='..target)
  else lowered=false;raising=true;contactSeen=false;sound('motor',.45);say('Лебёдка поднимает груз.')end
 end
end
for _,a in ipairs({{'operate','F'},{'camera_prev','Q'},{'camera_next','E'},{'reset','R'},{'captions','H'},{'metrics','F9'}})do
 assert(nc.input.register_action(a[1],{default_key=a[2],consume=true}))
 assert(nc.events.on('action:'..a[1],function(e)
  if e.data.phase~='pressed'then return end
  if a[1]=='operate'then interact()
  elseif a[1]=='camera_prev'then selectCamera(-1)
  elseif a[1]=='camera_next'then selectCamera(1)
  elseif a[1]=='reset'and ready then resetApparatus()
  elseif a[1]=='captions'then hidden=not hidden
  elseif a[1]=='metrics'then metric=not metric
  end
 end))
end
assert(nc.events.on('physics:result',function(e)
 local d=e.data
 if d.kind=='impact'and ((d.body==ids.load and d.other_body==ids.plate)or(d.body==ids.plate and d.other_body==ids.load))then
  if not contactSeen then sound('metal',.35);print('FPEI LOAD CONTACT')end;contactSeen=true
 end
end))
local function bootStep()
 if bootPhase<0 then
  -- Replication snapshots are published by a physics tick, not by on_start.
  bootWait=bootWait-1;if bootWait>0 then return end
  for _,j in ipairs(P.get_joints())do if j.owner=='fpei_plot'then cleanupJoints[#cleanupJoints+1]=j.handle end end
  for _,b in ipairs(P.get_snapshot().bodies)do if b.prefab:sub(1,10)=='fpei_plot.'then cleanupBodies[#cleanupBodies+1]=b.entity end end
  bootPhase=0;return
 elseif bootPhase==0 then
  -- A restored scene has 54 bodies and around 26 constraints. Never remove and
  -- rebuild all of them in one callback. Foreign mod bodies are left alone.
  for n=1,8 do
   local handle=table.remove(cleanupJoints)
   if not handle then break end
   if P.get_joint(handle)then assert(P.remove_joint(handle))end
  end
  if #cleanupJoints>0 then return end
  for n=1,12 do
   local id=table.remove(cleanupBodies)
   if not id then break end
   if P.get_body(id)then assert(nc.remove(id))end
  end
  if #cleanupBodies>0 then return end
  bootPhase=1
 elseif bootPhase==1 then
  body('architecture_visual','architecture_model',{0,0,0})
  body('signs_visual_a','signs_a_model',{0,0,0});body('signs_visual_b','signs_b_model',{0,0,0})
  makeRig(unlocked);bootPhase=2
 elseif bootPhase==2 then makeCable(connected);bootPhase=3
 elseif bootPhase==3 then
  lighting(powered,true)
  for i,c in ipairs(cameras)do
   local dx,dy,dz=c.target[1]-c.eye[1],c.target[2]-c.eye[2],c.target[3]-c.eye[3];local len=math.sqrt(dx*dx+dy*dy+dz*dz)
   local id=body('cctv'..i,'cctv',{c.eye[1]-.3*dx/len,c.eye[2]-.3*dy/len,c.eye[3]-.3*dz/len})
   local axisX,axisY,axisZ=dx/len,dy/len,dz/len;local w=1+axisZ;local norm=math.sqrt(w*w+axisX*axisX+axisY*axisY)
   if norm>.001 then assert(nc.set_rotation(id,w/norm,-axisY/norm,axisX/norm,0))end
  end
  ready=true;bootPhase=4
  say(powered and 'Питание восстановлено. Механизм подготовлен заново в контрольной точке.' or connected and 'Кабель подключён. Подойдите к рубильнику и нажмите F.' or 'Пилигрим / Резервный ввод. Доставьте кабель к силовому модулю.',7)
  print('FPEI READY checkpoint='..(finished and 4 or unlocked and 3 or powered and 2 or connected and 1 or 0))
 end
end
local function fixed(dt)
 if not ready then bootStep();return end
 age=age+dt;captionTime=math.max(0,captionTime-dt)
 local p=nc.player.get_state();if not p then return end
 -- Build decorative, non-colliding jacket bodies gradually, within the shared command budget.
 if #jackets<#cable+1 then
  local n=#jackets+1;local b=assert(P.get_body(cable[n]or ids.plug))
  local id=assert(P.create_body{prefab='fpei_plot.jacket',position=xyz(b.position)})
  assert(P.add_model(id,'core:rigid_body',{gravity_factor=0,category=4,mask=0,ccd=false,sleeping=false}))
  jackets[n]=id
 end
 if not connected then
  local b=assert(P.get_body(ids.plug));local targetPoint
  -- Both automatic transitions require a real one-metre proximity to the body.
  -- A loose cable receives no carry/pull force, irrespective of the player's location.
  if not held and distance(xyz(p.position),xyz(b.position))<=1 then
   held=true;say('Кабель подобран. Поднесите его к силовому разъёму.');print('FPEI CABLE PICKED')
  end
  if held and not plugging and distance(xyz(p.position),socket)<=1 then plugging=true;say('Силовой разъём: фиксация...')end
  if held then
   if plugging then targetPoint=socket else targetPoint={p.feet.x-.42,p.feet.y+.65,p.feet.z-.35}end
   local f={};for i,k in ipairs({'x','y','z'})do f[i]=clamp((targetPoint[i]-b.position[k])*(plugging and 900 or 320)-b.velocity[k]*(plugging and 110 or 75)+(i==2 and b.mass*9.81 or 0),-1300,1300)end
   assert(P.apply_force(ids.plug,f))
  end
  if plugging and distance(xyz(b.position),socket)<.19 then
   removeJoint('plug_lock');joint('plug_lock',{type='fixed',a=ids.frame,b=ids.plug});connected=true;plugging=false;sound('lock',.8);say('Кабель зафиксирован. Теперь включите рубильник F.',5);checkpoint();print('FPEI CABLE CONNECTED')
  end
 end
 local plate=assert(P.get_joint(joints.plate));local carriage=assert(P.get_joint(joints.carriage));local hoist=assert(P.get_joint(joints.hoist))
 assert(P.set_motor(joints.plate,clamp(-plate.coordinate*5,-.5,.5),1200,true))
 local error=target-carriage.coordinate
 assert(P.set_motor(joints.carriage,clamp(error*2,-.5,.5),20000,true));moving=math.abs(error)>.025
 if raising then
  assert(P.set_motor(joints.hoist,clamp(-hoist.coordinate*2,.08,.75),12000,true))
  if hoist.coordinate>-.02 then raising=false;assert(P.set_motor(joints.hoist,0,12000,true));say('Груз поднят. Выберите I или II, затем опустите груз.')end
 elseif lowered then assert(P.set_motor(joints.hoist,0,0,false))
 else assert(P.set_motor(joints.hoist,0,12000,true))end
 local load=assert(P.get_body(ids.load))
 if powered and lowered and contactSeen and plate.coordinate>.16 and math.abs(load.velocity.y)<.45 then dwell=dwell+dt else dwell=0 end
 if not unlocked and dwell>.65 then
  unlocked=true;sound('lock',.85);say('Фиксатор освобождён нагрузкой. Открывается проход.',5);checkpoint();print('FPEI INTERLOCK RELEASED angle='..plate.coordinate..' mass='..load.mass)
 end
 local pin=assert(P.get_joint(joints.pin));assert(P.set_motor(joints.pin,unlocked and pin.coordinate<.34 and .3 or 0,2500,true))
 if unlocked and joints.lock and pin.coordinate>.27 then removeJoint('lock');sound('motor',.6);print('FPEI DOOR UNLOCKED physical_pin='..pin.coordinate)end
 local door=assert(P.get_joint(joints.door))
 if unlocked and not joints.lock then
  local y=P.get_body(ids.door).position.y
  assert(P.set_motor(joints.door,clamp((5.6-y)*1.5,0,.65),22000,true))
 end
 local lever=assert(P.get_joint(joints.lever));assert(P.set_motor(joints.lever,clamp(((powered and .6 or -.6)-lever.coordinate)*4,-1.7,1.7),50,true))
 if unlocked and not finished and p.feet.z>10.5 then finished=true;say('FPEI / ПЕРЕХОД 02 — Система помнит.',9);checkpoint();sound('hum',.25);print('FPEI SCENE COMPLETE')end
 clock=clock+dt;humClock=humClock+dt;saveClock=saveClock+dt
 if powered and humClock>2.9 then humClock=0;sound('hum',.13)end
 if saveClock>5 then saveClock=0;checkpoint()end
 if clock<.1 then return end;clock=0
 -- Cosmetic 3D jacket follows the nodes. It has no contacts and supplies no forces.
 local previous={-1.8,.22,-10}
 for i=1,#cable+1 do
  local c=P.get_body(cable[i]or ids.plug)
  if c then
   local to=xyz(c.position);local dx,dy,dz=to[1]-previous[1],to[2]-previous[2],to[3]-previous[3]
   local len=math.sqrt(dx*dx+dy*dy+dz*dz)
   if jackets[i]and len>.001 then
    assert(nc.set_position(jackets[i],(to[1]+previous[1])/2,(to[2]+previous[2])/2,(to[3]+previous[3])/2))
    dx,dy,dz=dx/len,dy/len,dz/len
    if dy<-.9999 then assert(nc.set_rotation(jackets[i],0,1,0,0))else
     local w=1+dy;local norm=math.sqrt(w*w+dz*dz+dx*dx)
     assert(nc.set_rotation(jackets[i],w/norm,dz/norm,0,-dx/norm))
    end
   end
   previous=to
  end
 end
 local car=P.get_body(ids.carriage)
 nc.ui.beam(car.position.x,car.position.y-.1,car.position.z,load.position.x,load.position.y+.48,load.position.z,.33,.34,.31,.045,.18)
 local hint=''
 if not powered and near(p,controls.power,1.9)then hint=connected and 'F — включить рубильник' or 'Подключите кабель к силовому модулю'
 elseif powered and near(p,controls.selector,1.35)then hint='F — сменить плечо подвеса I / II'
 elseif powered and near(p,controls.hoist,1.5)then hint=lowered and 'F — поднять груз' or 'F — отпустить груз на плиту'
 elseif powered and not unlocked then hint='Масса × плечо. Подберите точку приложения веса.'end
 for _,where in ipairs({controls.power,controls.selector,controls.hoist})do
  if near(p,where,1.35)and not accessible(p,where,1.35)then hint='Поверните Пилигрима к панели мышью. F — действие.';break end
 end
 interactionPrompt(p)
 local alpha=hidden and 0 or 1
 assert(nc.ui.widget('feed','FPEI / CAMERA '..cameras[cameraIndex].name..'   Q <  > E',1,.65,.77,.71,alpha))
 assert(nc.ui.widget('chapter',age<7 and 'THERE IS A PLOT  /  FPEI — AUXILIARY 07'or' ',1,.8,.82,.77,alpha))
 assert(nc.ui.widget('hint',hint,1,.82,.8,.66,alpha))
 assert(nc.ui.widget('caption',captionTime>0 and caption or ' ',1,.73,.78,.77,alpha*math.min(1,captionTime)))
 assert(nc.ui.widget('metric',string.format('angle %.3f rad | mass %.0f kg | hoist %.2f m | arm %.2f m',plate.coordinate,load.mass,hoist.coordinate,.25+carriage.coordinate),1,.5,.65,.65,metric and alpha or 0))
end
return {
 on_start=function()
  local state=tonumber(nc.files.read('checkpoint.txt')or'0')or 0
  connected=state>=1;powered=state>=2;unlocked=state>=3;finished=state>=4
  assert(nc.world.set_environment{replace_room=true,ambient=.04,fog_r=.025,fog_g=.03,fog_b=.035,fog_start=22,fog_end=60,gi={experimental_version=0,min_x=-6,min_y=0,min_z=-11,max_x=6,max_y=8,max_z=19}})
  geometry(false)
  assert(nc.ui.hud('ui/hud.json'));hudReady=true;selectCamera(0)
  assert(nc.ui.widget('hint','Подготовка оборудования...',1,.82,.8,.66,1))
 end,
 on_fixed_update=fixed,on_save=checkpoint
}
