-- Physics Showcase. Real server models; presentation never changes simulation time.
if nc.session.get_state().world_preset~="physics_exam.exam" then return {} end
local stage,variant,phase,age=1,1,1,0
local ids,rigids,buoys,joints,jointPairs={},{},{},{},{}
local stats,wet,impactModels,cooldowns={},{},{},{}
local load,targetLoad,auto,autoAge=0,0,false,0
local visible,freeCamera=true,false
local frameClock,saveClock,restoreTicks=0,0,0
local wallResultCursor=0
local regionNames={"architecture","apparatus","connections","wall_cracks"}
local fieldLines={heading=1,parameters=2,result=3,controls=2}
local quality=assert(nc.settings.get("effects_quality"))
local fxScale=({Low=.4,Medium=1,High=1.45,Ultra=1.9})[quality] or 1
local configuredBudget=math.floor(nc.settings.get("server_debris_budget"))
local bodyBudget, compactBudget=configuredBudget,false
local loadStep=nc.settings.get("load_step")
local wallStyle=assert(nc.settings.get("wall_effect_style"))
-- Both recipes receive the same confirmed contact. Their fields describe only presentation.
local visual=nc.physics_visual.new({
 {event="impact",style="Concrete",material="core:steel",offset=.025,signal={field="normal_impulse",full=45000},sound="audio/concrete.wav",layers={
  {kind="dust",count=32,size=.58,lifetime=1.15,opacity=.61,color={.76,.71,.64},outward=2.0,rise=.6,spread={2.6,1.8,1.1},drag=1.7,gravity=.5,expansion=1.55},
  {kind="grit",count=15,size=.036,lifetime=.9,opacity=.86,color={.64,.6,.54},outward=1.2,rise=.95,spread={1.3,.9,.65},drag=.3,gravity=9.81,expansion=0,detached=true},
 }},
 {event="impact",style="Graphic",material="core:steel",offset=.025,signal={field="normal_impulse",full=45000},sound="audio/impact-pulse.wav",ring={segments=14,color={.25,.92,1},width=.024,lifetime=.34},layers={
  {kind="spark",count=13,size=.035,lifetime=.34,opacity=.95,color={.23,.92,1},outward=1.35,rise=.48,spread={2.1,1.8,.7},drag=2.2,gravity=0,expansion=0},
  {kind="spark",count=8,size=.05,lifetime=.42,opacity=.97,color={1,.69,.24},outward=1.5,rise=.35,spread={1.5,1.2,.6},drag=2.8,gravity=0,expansion=0,detached=true},
 }},
},quality,nc.ui)
local cases={
 {name="BASELINE",mass=1,speed=23,thickness="thin",strength=1,x=.5,y=1.5,support="clamped"},
 {name="LOW MASS",mass=.25,speed=23,thickness="thin",strength=1,x=.5,y=1.5,support="clamped"},
 {name="LOW SPEED",mass=1,speed=2,thickness="thin",strength=1,x=.5,y=1.5,support="clamped"},
 {name="THICK WALL",mass=1,speed=23,thickness="thick",strength=1,x=.5,y=1.5,support="clamped"},
 {name="STRONG CONCRETE",mass=1,speed=23,thickness="thin",strength=4,x=.5,y=1.5,support="clamped"},
 {name="MID SPEED",mass=1,speed=12,thickness="thin",strength=1,x=.5,y=1.5,support="clamped"},
 {name="OFFSET IMPACT",mass=1,speed=23,thickness="thin",strength=1,x=-1.1,y=1.9,support="clamped"},
 {name="LIGHTER SUPPORTS",mass=1,speed=16,thickness="thin",strength=1,x=.5,y=1.5,support="simply_supported"},
 {name="CENTRE / SAME ENERGY",mass=1,speed=16,thickness="thin",strength=1,x=0,y=1.5,support="clamped"},
 {name="NEAR SUPPORT / SAME ENERGY",mass=1,speed=16,thickness="thin",strength=1,x=1.5,y=1.5,support="clamped"}}
local cameras={
 {{4.0,2.5,3.2},{0,1.3,-3.8}},{{7.0,5.0,6.5},{0,.3,-1.2}},{{6.0,4.2,6.0},{0,3.2,-1.5}}}
local function v(p)return {p.x,p.y,p.z}end
local function length(p)return math.sqrt(p.x*p.x+p.y*p.y+p.z*p.z)end
local function label(id,text)
 local lines,line={},""
 for word in text:gmatch("%S+") do
  if #line>0 and #line+#word+1>44 then lines[#lines+1]=line;line=word
  else line=#line>0 and line.." "..word or word end
 end
 if #line>0 then lines[#lines+1]=line end
 for i=1,fieldLines[id] do assert(nc.ui.widget(id.."_"..i,lines[i] or " ",1,.94,.96,1,visible and 1 or 0)) end
end
local function overview()
 freeCamera=false
 assert(nc.camera.set_mode({experimental_version=0,mode="fixed",body_control=false,position=cameras[stage][1],target=cameras[stage][2]}))
end
local function registerMaterials()
 local wood=assert(nc.materials.get("core:wood"))
 assert(nc.materials.register({id="physics_exam:show_wood",physics=wood.physics,
  visual={base_color={.9,.85,.76},roughness=.88,base_color_texture="textures/wood-oak.png"},metadata={source="core:wood"}}))
 local concrete=assert(nc.materials.get("core:concrete"))
 local strong={};for k,value in pairs(concrete.physics) do strong[k]=value end
 strong.mechanics={young_modulus=30e9,tensile_strength=12e6,compressive_strength=120e6,fracture_energy=100}
 assert(nc.materials.register({id="physics_exam:strong_concrete",physics=strong,visual={base_color={.55,.55,.54},roughness=.95}}))
end
local function addModel(id,name,params)return assert(nc.physics.add_model(id,"core:"..name,params or {}))end
local function rigid(id,gravity)
 local h=addModel(id,"rigid_body",{gravity_factor=gravity,linear_damping=.035,angular_damping=.15,quality="advanced",ccd=true})
 rigids[id]=h;return h
end
local function body(name,prefab,position,material,gravity)
 local id=assert(nc.physics.create_body({prefab="physics_exam."..prefab,position=position,material=material}))
 ids[name]=id
 if gravity then rigid(id,gravity) end
 return id
end
local function impact(id)
 if not impactModels[id] then impactModels[id]=addModel(id,"impact") end
end
local function joint(name,spec)
 local h=assert(nc.physics.create_joint(spec));joints[name]=h
 jointPairs[name]={spec.a,spec.b,spec.type};return h
end
local function particles(kind,position,config)
 local e=config or {};e.kind=kind;e.position=position;e.count=math.max(1,math.min(96,math.floor((e.count or 8)*fxScale)))
 return nc.ui.particles(e)
end
local function sound(name,volume)
 if not cooldowns[name] or age-cooldowns[name]>.14 then nc.ui.sound("sounds/"..name..".wav",volume);cooldowns[name]=age end
end
local function dust(position,energy,ground)
 local strength=math.max(.2,math.min(1,math.sqrt(math.max(0,energy))/200))
 particles("dust",position,{count=ground and 8 or 20,size=ground and .3 or .4,lifetime=ground and .8 or 1.4,
  opacity=.14+strength*.12,color={.64,.63,.59},velocity={0,ground and .18 or .7,0},spread={1.1,.35,.7},drag=1.6,gravity=.5,expansion=1.4})
 if not ground then
  particles("grit",position,{count=14,size=.035,lifetime=1.8,opacity=.9,color={.62,.61,.58},velocity={0,1.2,1},spread={1.7,1.3,1.2},drag=.3,gravity=9.81,expansion=0})
 end
end
local function showConfirmedWallImpact(tick)
 if stats.wall_impact_sequence then return end
 local contact,detached=nil,0
 -- The notification and all results for this tick have already been committed by the server.
 for _,result in ipairs(assert(nc.physics.get_snapshot()).events) do
  if result.tick==tick then
   if result.kind=="impact" and result.entity==ids.cube and result.other==ids.wall and math.abs(result.normal.z)>.5 then
    contact=result
   elseif result.entity==ids.wall and (result.kind=="fracture" or result.kind=="spall") then
    detached=math.max(detached,result.values.detached_fragments or 0)
   end
  end
 end
 if not contact then return end
 stats.wall_impact_sequence=contact.sequence
 stats.wall_impact_tick=contact.tick
 stats.wall_impact_x,stats.wall_impact_y,stats.wall_impact_z=contact.point.x,contact.point.y,contact.point.z
 stats.wall_impact_style=wallStyle
 local _,audio=visual:present(contact,{style=wallStyle,detached_fragments=detached,facing={0,0,1}})
 stats.wall_impact_audio=audio==true and 1 or 0
end
local function clearRegions()for _,name in ipairs(regionNames) do assert(nc.world.remove_region(name)) end end
local function region(name,instances,boxes)
 assert(nc.world.set_region({id=name,instances=instances,boxes=boxes or {}}))
end
local function sceneGeometry()
 local instances,boxes={},{}
 local function box(x,y,z,sx,sy,sz,prefab,collision)
  instances[#instances+1]={prefab="physics_exam."..(prefab or "show_unit"),x=x,y=y,z=z,scale_x=sx,scale_y=sy,scale_z=sz}
  if collision then boxes[#boxes+1]={x=x,y=y,z=z,sx=sx,sy=sy,sz=sz} end
 end
 -- An open, neutral engineering pavilion. No mandatory GI.
 if stage==2 then
  box(0,-1.75,-1,11,.3,7,"show_dark",true)
  box(-5.3,-.7,-1,.35,2,6.6,nil,true);box(5.3,-.7,-1,.35,2,6.6,nil,true)
  box(0,-.7,-4.3,10.6,2,.35,nil,true);box(0,-.7,2.3,10.6,2,.35,nil,true)
  box(-10,-.1,0,9,.2,28,nil,true);box(10,-.1,0,9,.2,28,nil,true)
  box(0,-.1,8.3,11,.2,11.5,nil,true);box(0,-.1,-9.3,11,.2,9.5,nil,true)
  for _,z in ipairs({-4.5,2.5}) do box(0,.35,z,11,.08,.2,"show_accent",false) end
 else box(0,-.15,0,28,.3,28,nil,true) end
 for i=-10,10,2 do box(i,.012,5,.025,.02,1,"show_dark",false) end
 for _,x in ipairs({-10,10}) do box(x,.015,0,.06,.025,18,"show_accent",false) end
 if stage==1 then
  box(-2.35,1.5,-4,.45,3.3,.65,"show_dark",true)
  box(2.35,1.5,-4,.45,3.3,.65,"show_dark",true)
  box(0,3.17,-4,5.1,.3,.65,"show_dark",true)
  box(0,.025,-4,4.3,.05,.7,"show_dark",false)
  for i=0,6 do box(.5,.012,2-i*.8,.05,.02,.35,"show_accent",false) end
 elseif stage==3 then
  for _,x in ipairs({-4.4,4.4}) do
   box(x,3,-1.5,.3,6,.4,"show_dark",true)
   box(x,.15,-1.5,1.2,.3,1.5,"show_dark",true)
  end
  box(0,6.4,-1.5,9.8,.3,.5,"show_dark",true)
 end
 region("architecture",instances,boxes)
end
local function report()
 local lines={"Physics Showcase realtime","stage="..stage,"variant="..variant,"phase="..phase,"age="..age,
  "load_newtons="..load,"target_load_newtons="..targetLoad,"effects_quality="..quality,"server_debris_budget="..bodyBudget}
 for k,value in pairs(stats) do if type(value)=="number" or type(value)=="string" then lines[#lines+1]=k.."="..tostring(value) end end
 assert(nc.files.write("showcase-report.txt",table.concat(lines,"\n")))
end
local function saveState()
 local lines={"SHOWCASE5",string.format("S %d %d %d %.9f %.9f %.9f %d %.9f",stage,variant,phase,age,load,targetLoad,auto and 1 or 0,autoAge)}
 for name,id in pairs(ids) do if nc.physics.get_body(id) then lines[#lines+1]="E "..name.." "..id end end
 for name,pair in pairs(jointPairs) do lines[#lines+1]="J "..name.." "..pair[1].." "..pair[2].." "..pair[3] end
 for key,value in pairs(stats) do if type(value)=="number" then lines[#lines+1]="V "..key.." "..value end end
 assert(nc.files.write("showcase-state.txt",table.concat(lines,"\n")));report()
end
local function setup(which,whichVariant)
 clearRegions()
 for _,b in ipairs(nc.physics.get_snapshot().bodies) do assert(nc.remove(b.entity)) end
 stage=which;variant=whichVariant or 1;phase=1;age=0;frameClock=0;saveClock=0
 wallResultCursor=0
 ids,rigids,buoys,joints,jointPairs={},{},{},{},{};stats={};wet={};impactModels={};cooldowns={};load=0;targetLoad=0
 stats.compact_budget=compactBudget and 1 or 0
 sceneGeometry();overview();nc.ui.effect("clear",0,0,0,0,0,0)
 if stage==1 then
  local c=cases[variant]
  local wall=body("wall","wall_"..c.thickness,{0,1.5,-4},c.strength==1 and "core:concrete" or "physics_exam:strong_concrete")
  addModel(wall,"brittle_fracture",{fragment_pattern="prepared",cells_x=2,cells_y=2,supports=c.support,quality="standard",
   spall_threshold=.6,spall_depth_fraction=.4,spall_energy_fraction=.15,debris_lifetime=35,debris_budget=bodyBudget})
  local cube=body("cube","steel_cube",{c.x,c.y,2},"core:steel",0)
  if c.mass~=1 then assert(nc.entity.set_material_overrides(cube,{physics={mass=nc.physics.get_body(cube).mass*c.mass}})) end
  assert(nc.physics.update_model(rigids[cube],{linear_damping=0,angular_damping=0}));impact(cube)
  stats.mass=nc.physics.get_body(cube).mass;stats.speed=c.speed;stats.thickness=c.thickness=="thin" and .3 or .6
 elseif stage==2 then
  local water=body("water","show_water",{0,.4,-1})
  assert(nc.physics.set_fluid_volume(water,{min={-5,-2,-3},max={5,0,3},flow={0,0,.45},
   density=1000,drag_per_s=4,temperature_k=293.15,cooling_per_s=1}))
  local objects={{"wood","show_cube","physics_exam:show_wood",-3.7,-1.4},
   {"steel","show_cube","core:steel",-1.8,-1.4},{"rubber","show_ball","core:rubber",.1,-1.4},
   {"concrete","show_cube","core:concrete",2,-1.4},{"plank","show_plank","physics_exam:show_wood",3.4,.5}}
  for i,o in ipairs(objects) do
   local id=body(o[1],o[2],{o[4],3.3,o[5]},o[3],0)
   local angle=.1+(i%3)*.07
   assert(nc.set_rotation(id,math.cos(angle*.5),math.sin(angle*.5),0,0))
   if o[1]=="wood" then assert(nc.physics.set_thermal(id,343.15,1600)) end
   impact(id)
  end
 else
  local a=body("anchor_left","show_anchor",{-4.4,6,-1.5},"core:steel")
  local b=body("anchor_right","show_anchor",{4.4,6,-1.5},"core:steel")
  local na=body("nut_left","show_bolt",{-4.4,5.65,-1.5},"core:steel",1)
  local nb=body("nut_right","show_bolt",{4.4,5.65,-1.5},"core:steel",1)
  joint("left",{type="fixed",a=a,b=na,break_force=18000})
  joint("right",{type="fixed",a=b,b=nb,break_force=16000})
  for i=1,5 do
   local x=-2.8+(i-1)*1.4
   local deck=body("deck"..i,"show_deck",{x,3,-1.5},"core:steel",1);impact(deck)
   if i>1 then
    joint("hinge"..i,{type="hinge",a=ids["deck"..(i-1)],b=deck,anchor_a={x-.7,3,-1.5},anchor_b={x-.7,3,-1.5},axis={0,0,1},minimum=-.35,maximum=.35})
   end
  end
  local span=math.sqrt(1.6*1.6+2.65*2.65)
  joint("spring_left",{type="spring",a=na,b=ids.deck1,anchor_a={-4.4,5.65,-1.5},anchor_b={-2.8,3,-1.5},minimum=span,maximum=span,frequency=3.0,damping=.8})
  joint("spring_right",{type="spring",a=nb,b=ids.deck5,anchor_a={4.4,5.65,-1.5},anchor_b={2.8,3,-1.5},minimum=span,maximum=span,frequency=3.0,damping=.8})
  impact(na);impact(nb)
 end
 saveState()
end

local fractureEdges = {{-1.33050847,-0.69025424,-0.959375,-1.5},{-1.43387949,-0.60935518,-1.33050847,-0.69025424},{-2.0,-0.632,-1.43387949,-0.60935518},{0.225,-0.975,0.75,-1.5},{-0.3,-0.975,0.225,-0.975},{-0.78125,-1.5,-0.3,-0.975},{1.64375,-0.625,2.0,-0.625},{0.98005618,-1.44185393,1.64375,-0.625},{0.95769231,-1.5,0.98005618,-1.44185393},{-1.43387949,-0.60935518,-1.33099078,0.36808756},{-1.34423077,0.40192308,-1.33099078,0.36808756},{-1.63133803,0.61725352,-1.34423077,0.40192308},{-2.0,0.632,-1.63133803,0.61725352},{1.99375,0.625,2.0,0.625},{1.4845,0.043,1.99375,0.625},{1.4845,0.043,1.58214286,-0.54285714},{1.58214286,-0.54285714,1.64375,-0.625},{-1.63133803,0.61725352,-1.31607143,1.5},{-0.63522727,1.5,-0.53644578,1.06536145},{-0.53644578,1.06536145,0.15833333,0.89166667},{0.15833333,0.89166667,0.825,1.49772727},{0.825,1.49772727,0.82608696,1.5},{1.03076923,1.5,1.6369863,0.78356164},{1.6369863,0.78356164,1.99375,0.625},{-0.3,-0.975,-0.3,-0.2296875},{-0.33804348,-0.19402174,-0.3,-0.2296875},{-1.33050847,-0.69025424,-0.33804348,-0.19402174},{0.225,-0.975,0.275,-0.475},{0.10576923,-0.30576923,0.275,-0.475},{-0.3,-0.2296875,0.10576923,-0.30576923},{0.69,-0.475,0.98005618,-1.44185393},{0.275,-0.475,0.69,-0.475},{0.86515152,-0.25606061,1.58214286,-0.54285714},{0.69,-0.475,0.86515152,-0.25606061},{1.1155,0.207,1.4845,0.043},{0.84342105,-0.10394737,1.1155,0.207},{0.84342105,-0.10394737,0.86515152,-0.25606061},{0.705,-0.01166667,0.84342105,-0.10394737},{0.3,-0.07916667,0.705,-0.01166667},{0.10576923,-0.30576923,0.3,-0.07916667},{0.3,-0.07916667,0.3,0.41458333},{0.19010067,0.47869128,0.3,0.41458333},{-0.30155172,0.21051724,0.19010067,0.47869128},{-0.37918605,0.02197674,-0.30155172,0.21051724},{-0.37918605,0.02197674,-0.33804348,-0.19402174},{1.08510638,0.3893617,1.1155,0.207},{0.825,0.59166667,1.08510638,0.3893617},{0.53055556,0.39537037,0.825,0.59166667},{0.53055556,0.39537037,0.705,-0.01166667},{0.825,0.59166667,0.825,1.49772727},{1.08510638,0.3893617,1.6369863,0.78356164},{0.15833333,0.89166667,0.19010067,0.47869128},{0.3,0.41458333,0.53055556,0.39537037},{-0.5746732,0.96160131,-0.53644578,1.06536145},{-0.5746732,0.96160131,-0.30155172,0.21051724},{-1.33099078,0.36808756,-0.37918605,0.02197674},{-1.34423077,0.40192308,-0.5746732,0.96160131}}
local function crackedSurface()
 if not stats.hit_x or (stats.damage or 0)<.25 or stats.fractured==1 then return end
 local lines={}
 for _,edge in ipairs(fractureEdges) do
  local ax,ay,bx,by=edge[1],edge[2]+1.5,edge[3],edge[4]+1.5
  local dx,dy=(ax+bx)*.5-stats.hit_x,(ay+by)*.5-stats.hit_y
  if dx*dx+dy*dy<(.35+(stats.damage or 0)*.85)^2 and #lines<28 then
   local hits=nc.physics.query({kind="ray",origin={(ax+bx)*.5,(ay+by)*.5,-3.3},direction={0,0,-1},distance=1.2,ignore=ids.cube or 0})
   local hit=hits and hits[1];local b=hit and nc.physics.get_body(hit.entity)
   if hit and b and b.motion=="static" then
    local length=math.sqrt((bx-ax)^2+(by-ay)^2)
    local angle=math.atan(by-ay,bx-ax)
    if length>=.01 then lines[#lines+1]={prefab="physics_exam.crack_line",x=(ax+bx)*.5,y=(ay+by)*.5,z=hit.position.z+.003,
     qw=math.cos(angle*.5),qx=0,qy=0,qz=math.sin(angle*.5),scale_x=length,scale_y=.025,scale_z=.01} end
   end
  end
 end
 if #lines>0 then region("wall_cracks",lines);stats.crack_segments=#lines end
end
local function recoverHandles()
 rigids,buoys,impactModels={},{},{}
 for _,m in ipairs(nc.physics.get_instances()) do
  if m.model=="core:rigid_body" then rigids[m.entity]=m.handle
  elseif m.model=="core:buoyancy" then buoys[m.entity]=m.handle
  elseif m.model=="core:impact" then impactModels[m.entity]=m.handle end
 end
 joints={}
 for _,j in ipairs(nc.physics.get_joints()) do
  for name,pair in pairs(jointPairs) do if pair[1]==j.a and pair[2]==j.b and pair[3]==j.type then joints[name]=j.handle end end
 end
 for _,side in ipairs({"left","right"}) do if stage==3 and not joints[side] then stats["broken_"..side]=1 end end
 for _,entry in ipairs(nc.physics.get_snapshot().bodies) do
  local b=nc.physics.get_body(entry.entity)
  if b and b.motion=="dynamic" then impact(entry.entity) end
 end
 crackedSurface()
end
local function restoreState()
 local saved=nc.files.read("showcase-state.txt")
 if not nc.session.get_state().restored or not saved or not saved:match("^SHOWCASE5\n") then return false end
 local first=saved:match("\nS ([^\n]+)")
 local numbers={};if first then for word in first:gmatch("%S+") do numbers[#numbers+1]=tonumber(word) end end
 if #numbers~=8 or not numbers[1] or numbers[1]<1 or numbers[1]>3 or numbers[2]<1 or numbers[2]>#cases then return false end
 stage,variant,phase,age,load,targetLoad=numbers[1],numbers[2],numbers[3],numbers[4],numbers[5],numbers[6]
 auto=numbers[7]==1;autoAge=numbers[8]
 for name,id in saved:gmatch("\nE ([%w_]+) (%d+)") do ids[name]=tonumber(id) end
 for name,a,b,kind in saved:gmatch("\nJ ([%w_]+) (%d+) (%d+) ([%w_]+)") do jointPairs[name]={tonumber(a),tonumber(b),kind} end
 for name,value in saved:gmatch("\nV ([%w_]+) ([^\n]+)") do stats[name]=tonumber(value) end
 compactBudget=stats.compact_budget==1
 bodyBudget=compactBudget and 6 or configuredBudget
 if stage==1 and not nc.physics.get_body(ids.cube or 0) then return false end
 if stage==2 and not nc.physics.get_body(ids.wood or 0) then return false end
 if stage==3 and not nc.physics.get_body(ids.anchor_left or 0) then return false end
 sceneGeometry();overview();restoreTicks=2;return true
end
local function start()
 if phase~=1 then return end
 phase=2;age=0;stats.started=1
 if stage==1 then
  local history=assert(nc.physics.get_snapshot()).events
  wallResultCursor=history[#history] and history[#history].sequence or 0
  assert(nc.set_velocity(ids.cube,0,0,-cases[variant].speed))
 elseif stage==2 then
  for id,h in pairs(rigids) do assert(nc.physics.update_model(h,{gravity_factor=1}));assert(nc.wake(id)) end
 else
  targetLoad=loadStep;stats.load_steps=1
  if joints.hinge3 then assert(nc.physics.set_motor(joints.hinge3,.22,350,true)) end
 end
 saveState()
end
local function releaseCubeAfterContact()
 if stage~=1 or phase~=2 or stats.cube_released or not rigids[ids.cube] then return end
 for _,result in ipairs(assert(nc.physics.results(wallResultCursor))) do
  wallResultCursor=result.sequence
  if result.kind=="impact" and result.entity==ids.cube then
   -- This is the original launch mechanism, applied before the next physics step.
   assert(nc.physics.update_model(rigids[ids.cube],{gravity_factor=1}))
   assert(nc.wake(ids.cube))
   stats.cube_released=1
   return
  end
 end
end
local function nextStage()
 if phase==1 then start();return end
 if stage==1 then
  if not stats.contact then return end
  setup(1,variant%#cases+1)
 elseif phase==2 then phase=3;saveState()
 elseif phase==3 then phase=4;saveState()
 else setup(stage,variant) end
end
local function increaseLoad()
 if stage~=3 then return end
 if phase==1 then start()
 else targetLoad=math.min(60000,targetLoad+loadStep);stats.load_steps=(stats.load_steps or 1)+1 end
 stats.last_load=targetLoad;saveState()
end
local function ropeInstances()
 if stage~=3 then return end
 local instances={}
 local function rod(a,b,sx,color)
  local dx,dy,dz=b.x-a.x,b.y-a.y,b.z-a.z;local len=math.sqrt(dx*dx+dy*dy+dz*dz)
  if len<.01 then return end
  -- Rotate local +X into the actual measured attachment direction.
  local nx,ny,nz=dx/len,dy/len,dz/len
  local qw,qx,qy,qz=1+nx,0,-nz,ny;local norm=math.sqrt(qw*qw+qy*qy+qz*qz)
  if norm<.001 then qw,qx,qy,qz=0,0,1,0;norm=1 end
  instances[#instances+1]={prefab="physics_exam."..color,x=(a.x+b.x)*.5,y=(a.y+b.y)*.5,z=(a.z+b.z)*.5,
   qw=qw/norm,qx=qx/norm,qy=qy/norm,qz=qz/norm,scale_x=len,scale_y=sx,scale_z=sx}
 end
 for _,side in ipairs({"left","right"}) do
  local nut=nc.physics.get_body(ids["nut_"..side] or 0)
  local deck=nc.physics.get_body(ids[side=="left" and "deck1" or "deck5"] or 0)
  if nut and deck then rod(nut.position,deck.position,.028,"show_accent") end
 end
 for i=2,5 do
  local a,b=nc.physics.get_body(ids["deck"..(i-1)] or 0),nc.physics.get_body(ids["deck"..i] or 0)
  if a and b then rod(a.position,b.position,.025,"show_dark") end
 end
 region("connections",instances)
end
local function waterEffects()
 for _,role in ipairs({"wood","steel","rubber","concrete","plank"}) do
  local id=ids[role]
  local b=id and nc.physics.get_body(id)
  if b then
   local sample=nc.physics.get_fluid(id)
   local model=buoys[id] and nc.physics.get_model(buoys[id])
   local ratio=model and (model.state.submerged_volume or 0)/math.max(b.volume,.0001) or sample.submerged_fraction
   stats[role.."_wet"]=ratio;stats[role.."_y"]=b.position.y;stats[role.."_mass"]=b.mass
   if role=="wood" then
    local thermal=nc.physics.get_thermal(id)
    stats.wood_temperature=thermal and thermal.temperature_k or nil
    stats.wood_travel=b.position.z+1.4
   end
   if ratio<=0 then wet[id]=nil end
   if ratio>0 and not wet[id] and age>=(cooldowns["water:"..id] or 0) then
    cooldowns["water:"..id]=age+.18
    wet[id]=true;stats.water_entries=(stats.water_entries or 0)+1
    local p={b.position.x,.415,b.position.z};local power=math.min(1,length(b.velocity)/7)
    particles("ripple",p,{count=2,size=.45,lifetime=2.1,opacity=.45,color={.73,.86,.9},expansion=3,drag=0})
    particles("spark",p,{count=10,size=.055,lifetime=.45,opacity=.6,color={.6,.8,.92},velocity={0,2*power,0},spread={1.4,1,1.4},gravity=9.81,drag=.6,expansion=0})
    sound("water",.35+.2*power)
   elseif ratio>.85 and b.position.y<-.1 and age>(cooldowns["bubble"..id] or 0) then
    cooldowns["bubble"..id]=age+.35
    particles("bubble",{b.position.x,b.position.y+.3,b.position.z},{count=2,size=.05,lifetime=1.6,opacity=.4,color={.67,.84,.91},velocity={0,1,0},spread={.13,.15,.13},drag=.15,gravity=0,expansion=.2})
   end
  end
 end
end
local function updateHUD()
 local title=({"01 / STEEL + CONCRETE","02 / DENSITY + WATER","03 / CONSTRAINTS + FAILURE"})[stage]
 label("heading",title.."   "..(stage==1 and "FX: "..wallStyle or auto and "REALTIME TOUR" or "LIVE"))
 if stage==1 then
  local c=cases[variant]
  label("parameters",string.format("%s %d/%d | %.0f kg, %.0f m/s | wall 4x3x%.1f m",c.name,variant,#cases,stats.mass or 0,c.speed,stats.thickness or .3))
  label("result",phase==1 and string.format("READY — N launches cube. Server debris budget: %d bodies.",bodyBudget) or
   string.format("Damage %.3f | %d pieces / %d bodies | %d compound groups. N: next variant.",
    stats.damage or 0,stats.detached_pieces or 0,stats.detached_fragments or 0,stats.grouped_debris or 0))
  if phase~=1 and stats.budget_exceeded then label("result","Debris budget full. Wall remains in place. K: compare budget.") end
 elseif stage==2 then
  label("parameters",stats.wood_temperature and "Water 1000 kg/m3 | Current 0.45 m/s | Bath 20 C" or "WOOD 650 | STEEL 7800 | RUBBER 1100 | CONCRETE 2400 kg/m3. Water: 1000.")
  label("result",phase==1 and "READY — N releases all five bodies. Solid rubber is denser than water." or
   string.format("Wood %.0f%% wet | %.1f C | drift %.1f m. Steel y %.2f m | Rubber y %.2f m.",
    100*(stats.wood_wet or 0),(stats.wood_temperature or 293.15)-273.15,stats.wood_travel or 0,
    stats.steel_y or 3.3,stats.rubber_y or 3.3))
 else
  label("parameters",string.format("Fixed + hinges + springs + motor. Load %.0f / %.0f N. B: +%.0f N",load,targetLoad,loadStep))
  label("result",phase==1 and "READY — N starts motor and load ramp. B increases load." or
   string.format("LEFT %.0f / 18000 N | RIGHT %.0f / 16000 N | failed %d. N: observe/result.",stats.force_left or 0,stats.force_right or 0,(stats.broken_left or 0)+(stats.broken_right or 0)))
 end
 label("controls",stage==1 and "1/2/3 scene | N start/next | K budget | Y style | R tour | C camera | H HUD" or
  "1/2/3 scene | N start/next | B load | R realtime tour | C free/overview | H HUD")
end
local function physicsResult(e)
 local d=e.data
 if d.kind=="damage" and stage==1 and d.body==ids.wall then
  stats.damage=math.max(stats.damage or 0,d.max_damage or 0);stats.contact=1;stats.hit_x=d.x;stats.hit_y=d.y
  stats.kinetic_before=d.kinetic_before;stats.kinetic_after=d.kinetic_after
  stats.damage_allocation=d.damage_allocation;stats.fracture_work=d.fracture_work
  stats.support_influence=d.support_influence;stats.energy_estimated=d.energy_estimated
  if stats.damage<1 then crackedSurface() end
 elseif (d.kind=="fracture" or d.kind=="spall") and stage==1 and d.body==ids.wall then
  stats.detached_fragments=d.detached_fragments;stats.detached_mass=d.detached_mass;stats.release_energy=d.release_energy
  stats.detached_pieces=d.detached_pieces;stats.grouped_debris=d.grouped_debris
  stats.fragment_motion=d.fragment_motion;stats.unresolved_loss=d.unresolved_loss
  if d.kind=="fracture" then stats.fractured=1;nc.world.remove_region("wall_cracks") else stats.spalled=1;crackedSurface() end
  for _,b in ipairs(nc.physics.get_snapshot().bodies) do local state=nc.physics.get_body(b.entity);if state and state.motion=="dynamic" then impact(b.entity) end end
 elseif d.kind=="impact" then
  if stage==1 and phase==2 and d.body==ids.cube and d.other_body==ids.wall then
   stats.contact=1
   showConfirmedWallImpact(d.tick)
  end
  local speed=d.normal_speed or 0
  if speed>1 and d.y and d.y<.35 and age>(cooldowns["hit"..d.body] or 0) then
   cooldowns["hit"..d.body]=age+.4
   if stage==1 then dust({d.x,d.y+.03,d.z},d.relative_energy or 0,true);sound("concrete",math.min(.5,speed/25))
   elseif stage==3 then dust({d.x,d.y+.03,d.z},d.relative_energy or 0,true);sound("metal",math.min(.6,speed/20)) end
  end
 elseif d.kind=="joint_broken" and stage==3 then
  for name,h in pairs(joints) do if h==d.model then
   stats["broken_"..name]=1;stats["break_"..name]=age;stats["break_force_"..name]=d.force
   local pair=jointPairs[name];local b=pair and nc.physics.get_body(pair[2])
   if b then particles("grit",v(b.position),{count=7,size=.025,lifetime=.8,color={.65,.61,.48},velocity={0,.7,0},spread={.8,.8,.8},gravity=9.81,expansion=0});sound("metal",.7) end
  end end
 elseif d.kind=="fracture_budget_exceeded" then stats.budget_exceeded=1 end
end
for _,entry in ipairs({{"wall","1"},{"water","2"},{"chain","3"},{"next","N"},{"load","B"},{"replay","R"},{"camera","C"},{"diagnostics","H"},{"wall_style","Y"},{"debris_budget","K"}}) do
 assert(nc.input.register_action(entry[1],{default_key=entry[2],consume=entry[1]=="camera"}))
 assert(nc.events.on("action:"..entry[1],function(e)
  if e.data.phase~="pressed" then return end
  local name=entry[1]
  if name=="replay" then setup(1,1);auto=true;autoAge=0;start()
  elseif name=="camera" then
   if freeCamera then overview() else freeCamera=true;auto=false;assert(nc.camera.set_mode({experimental_version=0,mode="free",speed=6})) end
  elseif name=="diagnostics" then visible=not visible;updateHUD()
  elseif name=="wall_style" then
   if stage==1 then wallStyle=wallStyle=="Concrete" and "Graphic" or "Concrete";updateHUD() end
  elseif name=="debris_budget" then
   if stage==1 then
    compactBudget=not compactBudget;bodyBudget=compactBudget and 6 or configuredBudget
    auto=false;setup(1,variant);updateHUD()
   end
  elseif name=="load" then auto=false;increaseLoad()
  elseif name=="next" then auto=false;nextStage()
  else auto=false;setup(({wall=1,water=2,chain=3})[name],1) end
 end))
end
assert(nc.events.on("physics:result",physicsResult))
return {
 on_start=function()
  registerMaterials();assert(nc.ui.hud("ui/hud.json"))
  assert(nc.world.set_environment({replace_room=true,sky=true,sun_preset=1,sun_fill_falloff=false,ambient=.18,fog_start=75,fog_end=110,
   fog_r=.75,fog_g=.8,fog_b=.85,gi={experimental_version=0,min_x=-16,min_y=-3,min_z=-16,max_x=16,max_y=12,max_z=16}}))
  assert(nc.lighting.set_profile({experimental_version=0,units="legacy",ambient=.2,ambient_r=.88,ambient_g=.92,ambient_b=1,
   sun_intensity=1.2,sun_r=1,sun_g=.98,sun_b=.94}))
  if not restoreState() then setup(1,1) end
  updateHUD()
 end,
 on_fixed_update=function(dt)
  if restoreTicks>0 then restoreTicks=restoreTicks-1;if restoreTicks==0 then recoverHandles() end;return end
  releaseCubeAfterContact()
  if phase>1 then age=age+dt end
  if auto then
   autoAge=autoAge+dt
   if stage==1 and autoAge>=10 then setup(2,1);start()
   elseif stage==2 and autoAge>=21 then setup(3,1);start()
   elseif stage==3 then
    local desired=loadStep*(1+math.floor(math.max(0,autoAge-23)/2))
    if autoAge>=23 then targetLoad=math.min(60000,desired) end
    if autoAge>38 then auto=false;phase=4 end
   end
  end
  if stage==3 and phase>1 then
   load=load+(targetLoad-load)*math.min(1,dt*1.4)
   if ids.deck3 and nc.physics.get_body(ids.deck3) then assert(nc.physics.apply_force(ids.deck3,{0,-load,0})) end
   for _,side in ipairs({"left","right"}) do
    local state=joints[side] and nc.physics.get_joint(joints[side])
    stats["force_"..side]=state and state.force or 0
    if state and state.broken then stats["broken_"..side]=1 end
   end
   local stress=math.max((stats.force_left or 0)/18000,(stats.force_right or 0)/16000)
   if stress>.8 and not stats.broken_left and not stats.broken_right and age>(cooldowns.strain or 0) then
    cooldowns.strain=age+1.3;sound("metal",.16+.09*math.min(1,stress))
   end
   if joints.hinge3 and age>2 then nc.physics.set_motor(joints.hinge3,math.sin(age*.9)*.12,350,true) end
  end
  frameClock=frameClock+dt;saveClock=saveClock+dt
  if frameClock>=.1 then
   frameClock=0
   if stage==2 and phase>1 then waterEffects() elseif stage==3 then ropeInstances() end
   updateHUD()
  end
  if saveClock>=1 then saveClock=0;saveState() end
 end,
 on_save=function()saveState()end
}
