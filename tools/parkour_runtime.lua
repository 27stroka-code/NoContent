-- Gameplay template. build_parkour.py prepends compact geometry data.
if nc.session.get_state().world_preset~='parkour.ascent' then return {} end
local artStyle=nc.settings.get('art_style')~=false
assert(nc.materials.register{id='parkour:soft_matte',version=1,
 visual={base_color={1,1,1},roughness=.97,metallic=0,
 surface_resource=artStyle and 'materials/soft_matte.json' or 'materials/plain_matte.json'}})
local nodes,objects={},{}
local function ensureModel(name,y)
 if not objects[name] or not nc.get_entity(objects[name]) then objects[name]=assert(nc.spawn(name,0,y,0));assert(nc.entity.set_material(objects[name],'parkour:soft_matte')) end
end
assert(nc.events.on('entity:spawn',function(e)
 if e.data.prefab_id and e.data.prefab_id:sub(1,8)=='parkour.' then objects[e.data.prefab_id]=e.entity;assert(nc.entity.set_material(e.entity,'parkour:soft_matte')) end
end))
local phase,build,ready='decode',1,false
local needsRouteMigration=false
local elapsed,highest,finished,testRun=0,0,false,false
local hudClock,saveClock,restartUntil,visualClock=0,0,0,0
local function updateVisuals(height)
 local current=math.floor((height+.05)/100);local created,removed=0,0
 for zone=0,#ENCODED-1 do
  local name=string.format('parkour.section_%02d',zone)
  if math.abs(zone-current)<=2 then
   if (not objects[name] or not nc.get_entity(objects[name])) and created<2 then ensureModel(name,zone*100);created=created+1 end
  elseif objects[name] and removed<8 then
   assert(nc.remove(objects[name]));objects[name]=nil;removed=removed+1
  end
 end
end
local debugMode=nc.settings.get('debug')
local function save()
 assert(nc.files.write('progress.txt',string.format('%.3f %.3f %d %d wider_landings',elapsed,highest,finished and 1 or 0,testRun and 1 or 0)))
end
local function box(x,y,z,sx,sy,sz)return {x=x,y=y,z=z,sx=sx,sy=sy,sz=sz}end
local function rounded(n)return box(n.x,n.y-.25,n.z,n.w-2*BEVEL,.5,n.d-2*BEVEL)end
local function addRamp(out,a,b,width)
 local dx,dz=b[1]-a[1],b[3]-a[3];local l=math.sqrt(dx*dx+dz*dz)
 local sx,sz=-dz/l*width/2,dx/l*width/2
 local t={{a[1]-sx,a[2],a[3]-sz},{a[1]+sx,a[2],a[3]+sz},{b[1]+sx,b[2],b[3]+sz},{b[1]-sx,b[2],b[3]-sz}}
 -- x/z side vector gives upward winding.
 local bottom={};for i=1,4 do bottom[i]={t[i][1],t[i][2]-.3,t[i][3]}end
 local faces={t,{bottom[4],bottom[3],bottom[2],bottom[1]}}
 for i=1,4 do local j=i%4+1;faces[#faces+1]={t[i],bottom[i],bottom[j],t[j]}end
 for _,f in ipairs(faces)do for _,ids in ipairs({{1,2,3},{1,3,4}})do
  local tri={};for _,j in ipairs(ids)do for axis=1,3 do tri[#tri+1]=math.floor(f[j][axis]*100000+.5)/100000 end end
  out[#out+1]=tri
 end end
end
local function region(zone)
 local boxes,triangles={},{}
 for k=0,79 do
  local n=nodes[(zone-1)*80+k+1]
  if not n.ramp then boxes[#boxes+1]=rounded(n)end
  if n.ramp or (LAYOUT[zone]==5 and k==29)then
   local prev=nodes[(zone-1)*80+k];local a={prev.x,prev.y,prev.z};local b={n.x,n.y,n.z}
   local dx,dz=b[1]-a[1],b[3]-a[3];local len=math.sqrt(dx*dx+dz*dz)
   if k==16 then local d=math.max(prev.w,prev.d)/2;a[1]=a[1]+dx/len*d;a[3]=a[3]+dz/len*d end
   if k==29 then local d=math.max(n.w,n.d)/2;b[1]=b[1]-dx/len*d;b[3]=b[3]-dz/len*d end
   addRamp(triangles,a,b,2.8)
  end
 end
 for row in ARCH[zone]:gmatch('[^;]+')do
  local x,y,z,w,h,d=row:match('([^,]+),([^,]+),([^,]+),([^,]+),([^,]+),([^,]+)')
  boxes[#boxes+1]=box(tonumber(x)/100,(zone-1)*100+tonumber(y)/100,tonumber(z)/100,
   tonumber(w)/100,tonumber(h)/100,tonumber(d)/100)
 end
 for row in ALT[zone]:gmatch('[^;]+')do
  local x,z,y,w,d,depth=row:match('([^,]+),([^,]+),([^,]+),([^,]+),([^,]+),([^,]+)')
  x,z,y,w,d,depth=tonumber(x)/100,tonumber(z)/100,tonumber(y)/100,tonumber(w)/100,tonumber(d)/100,tonumber(depth)/100
  boxes[#boxes+1]=box(x,(zone-1)*100+y-depth/2,z,w-.06,depth,d-.06)
 end
 assert(nc.world.set_region{id=string.format('section_%02d',zone-1),boxes=boxes,triangles=triangles})

end
local function restart()
 elapsed=0;finished=false;testRun=debugMode;restartUntil=0
 local n=nodes[1];assert(nc.player.teleport(n.x,.04,n.z));save()
end
local function debugJump(direction)
 if not ready or not debugMode then return end
 local p=nc.player.get_state().feet;local section=math.max(1,math.min(#ENCODED,math.floor(p.y/100)+1+direction))
 local n=nodes[(section-1)*80+1];testRun=true;finished=false
 assert(nc.player.teleport(n.x,n.y+.04,n.z));save()
end
for _,a in ipairs({{'restart','R'},{'debug_prev','F6'},{'debug_next','F7'}})do
 if a[1]=='restart' or debugMode then
  assert(nc.input.register_action(a[1],{default_key=a[2],consume=true}))
  assert(nc.events.on('action:'..a[1],function(e)
   if not ready or e.data.phase~='pressed'then return end
   if a[1]=='restart'then if restartUntil>elapsed then restart()else restartUntil=elapsed+3;nc.ui.notify('Нажмите R ещё раз: начать восхождение заново')end
   else debugJump(a[1]=='debug_prev' and -1 or 1)end
  end))
 end
end
return {
 on_start=function()
  assert(nc.world.set_environment(ENV))
  assert(nc.lighting.set_profile{experimental_version=0,units='legacy',ambient=.49,
   ambient_r=.92,ambient_g=.96,ambient_b=1, sun_intensity=.73,sun_r=1,sun_g=1,sun_b=1,
   fog=true,fog_r=.60,fog_g=.74,fog_b=.91,fog_start=220,fog_end=2600,hdr=false})
  assert(nc.ui.hud('ui/hud.json'))
  local old=nc.files.read('progress.txt')
  if old then local t,h,f,d=old:match('^(%S+) (%S+) (%d) (%d)');elapsed=math.max(0,tonumber(t)or 0);highest=math.max(0,math.min(FINISH.y,tonumber(h)or 0));finished=f=='1';testRun=d=='1'end
  if debugMode then testRun=true end
  local p=nc.player.get_state().feet
  local restored=nc.session.get_state().restored
  needsRouteMigration=restored and not (old and old:match(' wider_landings$'))
  if not restored then
   local line=ENCODED[1]:match('^[^;]+');local x,z=line:match('([^,]+),([^,]+)')
   assert(nc.player.teleport(tonumber(x)/100,.04,tonumber(z)/100));p=nc.player.get_state().feet
  end
  -- Support exists only while the loading overlay is visible.
  assert(nc.world.set_region{id='loading',boxes={box(p.x,p.y-.25,p.z,8,.5,8)}})
 end,
 on_update=function(dt)
  if not ready then
   if phase=='decode'then
    local i=(build-1)*80
    for row in ENCODED[build]:gmatch('[^;]+')do
     local x,z,w,d=row:match('([^,]+),([^,]+),([^,]+),([^,]+)')
     if not x then x,z,w=row:match('([^,]+),([^,]+),([^,]+)');d=w end
     local k=i%80
     nodes[#nodes+1]={x=tonumber(x)/100,z=tonumber(z)/100,y=i*1.25,w=tonumber(w)/100,d=tonumber(d)/100,ramp=LAYOUT[build]==5 and k>=16 and k<=28};i=i+1
    end
    build=build+1;if build>#ENCODED then phase='geometry';build=1 end
   elseif phase=='geometry'then region(build);build=build+1
    if build>#ENCODED then
     local b={}
     for _,r in ipairs(ENDS)do b[#b+1]=box(r[1],r[2],r[3],r[4],r[5],r[6])end
     assert(nc.world.set_region{id='ends',boxes=b});ensureModel('parkour.ends',0);ensureModel('parkour.landmarks',0)
     local oldHeight=nc.player.get_state().feet.y
     assert(nc.world.remove_region('loading'))
     if needsRouteMigration then
      -- A previous revision wound around the tower on a different centreline.
      -- Resume from the nearest platform at or below the recorded elevation.
      local target=oldHeight>=FINISH.y-.05 and FINISH or nodes[math.max(1,math.floor((oldHeight+.05)/1.25)+1)]
      assert(nc.player.teleport(target.x,target.y+.04,target.z))
     end
     ready=true;nc.ui.widget('loading','',1,1,1,1,0)
     print('[PARKOUR] ready sections='..#ENCODED..' nodes='..#nodes..' summit='..FINISH.y)
    end
   end
   return
  end
  local state=nc.player.get_state();local p=state.feet
  visualClock=visualClock+dt;if visualClock>=.15 then visualClock=0;updateVisuals(p.y)end
  if not state.cursor and not finished then elapsed=elapsed+dt end
  highest=math.max(highest,math.min(FINISH.y,p.y))
  if not finished and state.grounded and math.abs(p.x-FINISH.x)<4.7 and math.abs(p.z-FINISH.z)<4.7 and math.abs(p.y-FINISH.y)<.12 then
   finished=true;save();print('[PARKOUR] summit reached test='..tostring(testRun)..' time='..elapsed)
  end
  saveClock=saveClock+dt;if saveClock>=5 then saveClock=0;save()end
  hudClock=hudClock+dt;if hudClock<.1 then return end;hudClock=0
  local section=math.max(1,math.min(#NAMES,math.floor((math.max(p.y,0)+.05)/100)+1))
  assert(nc.ui.widget('height',string.format('%.1f / %d м',math.max(0,p.y),FINISH.y),1,1,1,1,1))
  assert(nc.ui.widget('best',string.format('Максимум %.1f м',highest),1,.8,.86,.94,1))
  assert(nc.ui.widget('time',string.format('%02d:%02d:%02d%s',math.floor(elapsed/3600),math.floor(elapsed/60)%60,math.floor(elapsed)%60,testRun and ' · ТЕСТ' or ''),1,.8,.86,.94,1))
  assert(nc.ui.widget('chapter',finished and 'ВЕРШИНА · 2300 М' or string.format('%02d · %s',section,NAMES[section]),1,1,.85,.45,1))
 end
}
