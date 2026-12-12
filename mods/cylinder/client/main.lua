-- All map geometry and lifecycle belong to this regular mod.
local N,RADIAL,H,STEPS=192,50,89,500
local RI,RO,SI,SO,GI=25,35,22,25,21.8
local tau,start=math.pi*2,math.pi/2
local stages={
 {"floor",19008},{"inner",2304},{"outer",2304},
 {"top",384},{"bottom",384},{"foundation",384},{"under",192},
 {"ramp",1000},{"guard_outer",1000},{"guard_inner",1000},{"guard_top",1000},
 {"stair_bottom",2000},{"stair_inner",1000},{"stair_outer",1000},
 {"bottom_risers",1996},{"stair_endcaps",8},{"landing",2},{"endcaps",4}
}
local active,ready=false,false
local stage,within,batches,totalTriangles=1,0,0,0
local pending
local objects={}
local age=0
local spawn={x=0,y=.04,z=16}
local function height(x,z)
 local d=((x+11)^2+z*z)/81
 local hill=3*math.max(0,1-d)^2
 local r=math.sqrt(((x-10)/7)^2+(z/6)^2)
 return hill-5*math.max(0,math.min(1,(1-r)/.85))
end
local function polar(r,a,y)return {r*math.cos(a),y,r*math.sin(a)}end
local function fp(r,a)
 local p=polar(r,a,0);p[2]=height(p[1],p[3]);return p
end
local function reverse(p)return {p[4],p[3],p[2],p[1]}end
local function annulus(ra,rb,a,b,y)
 return {polar(ra,a,y),polar(ra,b,y),polar(rb,b,y),polar(rb,a,y)}
end
local function wall(r,a,b,ya,yb)
 return {polar(r,a,ya),polar(r,b,ya),polar(r,b,yb),polar(r,a,yb)}
end
local function angle(i)return start+tau*2*i/STEPS end
local function ramp(i,inside,outside,offset)
 local a,b=angle(i),angle(i+1)
 local ya,yb=H*i/STEPS+offset,H*(i+1)/STEPS+offset
 return {polar(inside,a,ya),polar(inside,b,yb),polar(outside,b,yb),polar(outside,a,ya)}
end
local function triangle(a,b,c)
 local t={a[1],a[2],a[3],b[1],b[2],b[3],c[1],c[2],c[3]}
 -- Weld shared vertices, including the sin(2*pi) seam, in native meshes.
 for i=1,9 do t[i]=math.floor(t[i]*1000000+.5)/1000000 end
 return t
end
local function quad(p,face)
 if face==0 then return triangle(p[1],p[2],p[3])end
 return triangle(p[1],p[3],p[4])
end
local function nextTriangle()
 while stages[stage]and within>=stages[stage][2]do stage=stage+1;within=0 end
 if not stages[stage]then return end
 local kind,i=stages[stage][1],within;within=within+1
 if kind=="floor"then
  if i<N then return triangle(fp(0,0),fp(.5,tau*(i+1)/N),fp(.5,tau*i/N))end
  local j=math.floor((i-N)/2);local r=math.floor(j/N)+1;local s=j%N
  return quad({fp(r*.5,tau*s/N),fp(r*.5,tau*(s+1)/N),fp((r+1)*.5,tau*(s+1)/N),fp((r+1)*.5,tau*s/N)},(i-N)%2)
 end
 local face=i%2;local j=math.floor(i/2);local s=j%N
 local a,b=tau*s/N,tau*(s+1)/N
 if kind=="inner"or kind=="outer"then
  local layer=math.floor(j/N);local p=wall(kind=="inner"and RI or RO,a,b,H*layer/6,H*(layer+1)/6)
  return quad(kind=="inner"and p or reverse(p),face)
 elseif kind=="top"then return quad(annulus(RI,RO,a,b,H),face)
 elseif kind=="bottom"then return quad(reverse(annulus(RI,RO,a,b,0)),face)
 elseif kind=="foundation"then return quad(reverse(wall(RO,a,b,-6,0)),face)
 elseif kind=="under"then return triangle({0,-6,0},polar(RO,tau*i/N,-6),polar(RO,tau*(i+1)/N,-6))
 elseif kind=="ramp"then return quad(ramp(j,SI,SO,0),face)
 elseif kind=="stair_bottom"then
  -- Keep the walking surface smooth, but make the underside match each
  -- visible 20 cm concrete tread. Split at SI to weld the guard foot too.
  local step=math.floor(j/2);local inside=j%2==0 and GI or SI
  local outside=j%2==0 and SI or SO
  return quad(reverse(annulus(inside,outside,angle(step),angle(step+1),H*(step+1)/STEPS-.20)),face)
 elseif kind=="stair_inner"or kind=="stair_outer"then
  local r=kind=="stair_inner"and GI or SO
  local bottom=H*(j+1)/STEPS-.20
  local p=wall(r,angle(j),angle(j+1),bottom,bottom)
  p[3][2]=H*(j+1)/STEPS;p[4][2]=H*j/STEPS
  return quad(kind=="stair_outer"and reverse(p)or p,face)
 elseif kind=="bottom_risers"then
  local step=math.floor(j/2)+1;local inside=j%2==0 and GI or SI
  local outside=j%2==0 and SI or SO;local a=angle(step)
  local low,high=H*step/STEPS-.20,H*(step+1)/STEPS-.20
  return quad({polar(inside,a,low),polar(outside,a,low),polar(outside,a,high),polar(inside,a,high)},face)
 elseif kind=="stair_endcaps"then
  local step=j<2 and 0 or STEPS;local inside=j%2==0 and GI or SI
  local outside=j%2==0 and SI or SO;local a=angle(step)
  local top=H*step/STEPS;local bottom=H*(step==0 and 1 or step)/STEPS-.20
  local p={polar(inside,a,bottom),polar(outside,a,bottom),polar(outside,a,top),polar(inside,a,top)}
  return quad(step==0 and reverse(p)or p,face)
 elseif kind=="guard_top"then return quad(ramp(j,GI,SI,1),face)
 elseif kind=="guard_outer"or kind=="guard_inner"then
  local r=kind=="guard_outer"and SI or GI
  local p=wall(r,angle(j),angle(j+1),0,1)
  p[1][2]=H*j/STEPS;p[2][2]=H*(j+1)/STEPS
  p[3][2]=H*(j+1)/STEPS+1;p[4][2]=H*j/STEPS+1
  return quad(kind=="guard_outer"and reverse(p)or p,face)
 elseif kind=="landing"then return quad(annulus(SI,RI,start,start+.09,H),face)
 elseif kind=="endcaps"then
  local t=j==0 and 0 or STEPS;local a=angle(t);local y=H*t/STEPS
  local p={polar(GI,a,y),polar(SI,a,y),polar(SI,a,y+1),polar(GI,a,y+1)}
  return quad(t==0 and reverse(p)or p,face)
 end
 error("Unknown collision stage")
end
local function safe(p)
 return p.x*p.x+p.z*p.z<36*36 and p.y>=-5.3 and p.y<96
end
local function repairStairPose(p,crouched)
 local r=math.sqrt(p.x*p.x+p.z*p.z)
 if r+.28<=GI or r-.28>=SO then return p,false end
 local phase=((math.atan(p.z,p.x)-start)%tau)/tau
 local bodyHeight=crouched and 1.04 or 1.9
 for turn=0,1 do
  local progress=(phase+turn)*STEPS/2
  local top=H*progress/STEPS
  local bottom=H*(math.floor(progress)+1)/STEPS-.20
  -- Preserve valid positions on the ramp and genuinely clear space below it.
  -- Old top-only collision could save a capsule intersecting the concrete.
  if p.y<top-.08 and p.y+bodyHeight>bottom+.01 then
   local a=start+tau*phase
   return {x=(SI+SO)/2*math.cos(a),y=top+.05,z=(SI+SO)/2*math.sin(a)},true
  end
 end
 return p,false
end
assert(nc.events.on("entity:spawn",function(e)
 if active and(e.data.prefab_id=="cylinder.shell"or e.data.prefab_id=="cylinder.sand"or e.data.prefab_id=="cylinder.water")then
  objects[e.data.prefab_id]=e.entity
 end
end))
return {
 on_start=function()
  if nc.session.get_state().world_preset~="cylinder.day_cylinder"then return end
  assert(nc.world.sky_version==1 and nc.world.surface_version==1,"This map needs outdoor sky and continuous surfaces")
  assert(nc.world.set_environment{replace_room=true,sky=true,sun_preset=1,
   fog_r=.69,fog_g=.79,fog_b=.90,fog_start=110,fog_end=128,ambient=.42,
   gi={experimental_version=0,min_x=-35,min_y=-6,min_z=-35,max_x=35,max_y=90,max_z=35}})
  active=true
  local state=nc.player.get_state();local p=state.feet
  if not nc.session.get_state().restored or not safe(p)then
   assert(nc.player.teleport(spawn.x,spawn.y,spawn.z));p=spawn
  else
   local repaired;p,repaired=repairStairPose(p,state.crouched)
   if repaired then
    assert(nc.player.teleport(p.x,p.y,p.z))
    print("[CYLINDER] restored_stair_pose_repaired=1")
   end
  end
  -- A real temporary floor preserves the current pose while regions load.
  assert(nc.world.set_region{id="loading_support",boxes={{x=p.x,y=p.y-.25,z=p.z,sx=32,sy=.5,sz=32}}})
  print("[CYLINDER] active wall_height=89 inner_radius=25 thickness=10 pond_depth=5 dune_height=3")
 end,
 on_update=function(dt)
  if not active then return end
  age=age+dt;if age<.20 then return end
  for _,prefab in ipairs({"cylinder.shell","cylinder.sand","cylinder.water"})do
   if not objects[prefab]or not nc.get_entity(objects[prefab])then objects[prefab]=assert(nc.spawn(prefab,0,0,0))end
  end
  if not ready then
   if not pending then pending={id="surface_"..batches,triangles={}}end
   local finished=false
   -- Keep procedural math inside the normal Lua instruction/time budget.
   -- A bounded native region is committed after several small build slices.
   for i=1,64 do local t=nextTriangle();if not t then finished=true;break end
    pending.triangles[#pending.triangles+1]=t;if #pending.triangles>=480 then break end
   end
   if #pending.triangles>=480 or finished then
    if #pending.triangles>0 then assert(nc.world.set_region(pending));batches=batches+1;totalTriangles=totalTriangles+#pending.triangles end
    pending=nil
    if finished then
     assert(nc.world.remove_region("loading_support"));ready=true
     print("[CYLINDER] ready regions="..batches.." triangles="..totalTriangles.." stairs=500 rise=0.178 top=89 closed_stairs=1")
    end
   end
  end
  local p=nc.player.get_state().feet
  if p.y< -8 or p.x*p.x+p.z*p.z>43*43 then assert(nc.player.teleport(spawn.x,spawn.y,spawn.z))end
 end
}
