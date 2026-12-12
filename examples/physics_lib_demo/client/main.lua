-- A regular mod. No formulas, native plugin, private engine access or C++ QA hook.
-- Installed demos must not populate unrelated maps, even if enabled globally.
if nc.session.get_state().world_preset~="physics_lib_demo.lab" then return {} end
local ids,models,joints,age,loaded,reported={}, {}, {},0,false,false
local metrics={};local rows={"time,body,mass,x,y,z,vx,vy,vz"}
local function own(name) return "physics_lib_demo:"..name end
local function material(name,physics,visual)
    assert(nc.materials.register({id=own(name),physics=physics,visual=visual}))
end
material("wood",{density=500,friction=.5,restitution=.05},{base_color={.5,.29,.1},roughness=.85})
material("rubber",{density=1100,friction=.8,restitution=.9},{base_color={.45,.025,.015},roughness=.7})
material("dead",{density=1100,friction=.8,restitution=.02},{base_color={.04,.09,.36},roughness=.95})
material("slick",{density=500,friction=.001,restitution=0},{base_color={.03,.4,.45},roughness=.1})
material("grip",{density=500,friction=.95,restitution=0},{base_color={.65,.43,.035},roughness=.95})
material("concrete",{density=2400,friction=.65,restitution=.05,breakable=true,fracture_group="brittle",
    mechanics={young_modulus=30e9,poisson_ratio=.2,tensile_strength=3e6,compressive_strength=30e6,fracture_energy=100}},
    {base_color={.48,.5,.51},roughness=.95})

local function body(name,prefab,position,materialName)
    local id=assert(nc.physics.create_body({prefab="physics_lib_demo."..prefab,position=position,material=materialName}))
    ids[name]=id;return id
end
local function model(name,id,kind,params)
    models[name]=assert(nc.physics.add_model(id,"core:"..kind,params or {}));return models[name]
end
local function rigid(name,id,gravity)
    return model(name,id,"rigid_body",{gravity_factor=gravity,linear_damping=0,angular_damping=0,quality="standard"})
end
local function loadJoint()
    if ids.connector then assert(nc.physics.apply_impulse(ids.connector,{0,600,0}));loaded=true end
end
local function start()
    for _,b in ipairs(nc.physics.get_snapshot().bodies) do nc.remove(b.entity) end
    ids,models,joints,metrics,rows={}, {}, {},{}, {"time,body,mass,x,y,z,vx,vy,vz"};age=0;loaded=false;reported=false
    local rubber=body("bouncy","ball",{-8,3,2},own("rubber"));rigid("bouncy_body",rubber,1);model("bouncy_impact",rubber,"impact")
    local dead=body("dead","ball",{-6,3,2},own("dead"));rigid("dead_body",dead,1);model("dead_impact",dead,"impact")
    local slick=body("slick","block",{-8,.4,-3},own("slick"));rigid("slick_body",slick,1)
    local grip=body("grip","block",{-8,.4,-1},own("grip"));rigid("grip_body",grip,1)
    assert(nc.set_velocity(slick,3,0,0));assert(nc.set_velocity(grip,3,0,0))
    local anchor=body("spring_anchor","anchor",{7,5,-4},"core:steel")
    local hanging=body("spring_body","block",{8.8,5,-4},own("wood"));rigid("spring_body",hanging,1)
    model("spring",hanging,"spring_damper",{other_body=anchor,rest_length=1.3,frequency=1.8,damping=.35})
    local hingeAnchor=body("hinge_anchor","anchor",{-5,4,-6},"core:steel")
    local beam=body("hinge","beam",{-4.2,4,-6},own("wood"));rigid("hinge_body",beam,1)
    joints.hinge=assert(nc.physics.create_joint({type="hinge",a=hingeAnchor,b=beam,anchor_a={-5,4,-6},anchor_b={-5,4,-6},axis={0,0,1},motor=true,motor_speed=.6,motor_force=1000}))
    local jointAnchor=body("joint_anchor","anchor",{4,4,1},"core:steel")
    local connector=body("connector","block",{4,3,1},own("wood"));rigid("connector_body",connector,1)
    joints.breakable=assert(nc.physics.create_joint({type="fixed",a=jointAnchor,b=connector,break_force=1500}))
    local wall=body("wall","wall",{0,1.5,-5},own("concrete"))
    model("wall_damage",wall,"brittle_fracture",{quality="standard",supports="clamped",cells_x=2,cells_y=2,
        static_fragment="physics_lib_demo.static_cell",dynamic_fragment="physics_lib_demo.dynamic_cell"})
    -- Offset the firing lane from the player's default spawn; a real rebound
    -- must not settle against the observer's camera after the experiment.
    local projectile=body("steel_cube","steel_cube",{1,1.5,-1},"core:steel");rigid("cube_body",projectile,0);model("cube_impact",projectile,"impact")
    assert(nc.set_velocity(projectile,0,0,-23))
    local floating=body("float","block",{6,1.6,6},own("wood"));rigid("float_body",floating,1)
    model("buoyancy",floating,"buoyancy",{water_level=1.5,fluid_density=1000})
    model("water_drag",floating,"fluid_resistance",{water_level=1.5,fluid_density=1000,drag_coefficient=.8,linear_drag=5})
    assert(nc.world.set_region({id="water_marker",instances={{prefab="physics_lib_demo.water_visual",x=6,y=1.5,z=6}},boxes={}}))
    local drag=body("drag","ball",{9,5,3},own("dead"));rigid("drag_body",drag,0)
    model("air_drag",drag,"aerodynamic_drag",{air_density=1.225,drag_coefficient=2,area=2})
    assert(nc.set_velocity(drag,-4,0,0))
    local snapshot=nc.physics.get_snapshot();local first=snapshot.bodies[1];local original=nc.physics.get_body(first.entity).position.x
    first.position.x=999;assert(nc.physics.get_body(first.entity).position.x==original)
    metrics.authority=nc.physics.diagnostics().authority
    nc.ui.label("help","Physics Lib: R — повторить; B — нагрузить крепление. Отчёт сохраняется в папку сессии.","bottom_left",30,0)
end
assert(nc.input.register_action("reset_lab",{default_key="R"}))
assert(nc.input.register_action("load_joint",{default_key="B"}))
assert(nc.events.on("action:reset_lab",function(e) if e.data.phase=="pressed" then start() end end))
assert(nc.events.on("action:load_joint",function(e) if e.data.phase=="pressed" then loadJoint() end end))
assert(nc.events.on("physics:result",function(e)
    assert(e.data.source=="server")
    if e.data.kind=="joint_broken" then metrics.joint_broken=1 end
    if e.data.kind=="fracture" then metrics.wall_fractured=1 end
    if e.data.kind=="damage" then metrics.wall_damage=math.max(metrics.wall_damage or 0,e.data.max_damage or 0);metrics.wall_impulse=e.data.normal_impulse end
    if e.data.kind=="impact" and e.data.body==ids.steel_cube then metrics.cube_speed=math.max(metrics.cube_speed or 0,e.data.normal_speed or 0) end
end))
return {
    on_start=function()
        if nc.session.get_state().restored then
            nc.ui.label("restored","Physics Lib: сохранённая физика восстановлена сервером. R — новый опыт.","bottom_left",30,0)
        else start() end
    end,
    on_fixed_update=function(dt)
        if reported or not ids.float then return end
        age=age+dt
        if age>1.5 and not loaded then loadJoint() end -- Apply a load; breaking still depends on solver reaction.
        if math.floor(age*10)~=math.floor((age-dt)*10) then
            for name,id in pairs(ids) do
                local b=nc.get_entity(id)
                if b then rows[#rows+1]=string.format("%.3f,%s,%.6f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f",age,name,b.mass,b.position.x,b.position.y,b.position.z,b.velocity.x,b.velocity.y,b.velocity.z) end
            end
        end
        if age>=5 then
            local drag=assert(nc.get_entity(ids.drag));local buoy=assert(nc.physics.get_model(models.buoyancy));local slick=assert(nc.get_entity(ids.slick));local grip=assert(nc.get_entity(ids.grip))
            metrics.drag_speed=math.abs(drag.velocity.x);metrics.submerged_volume=buoy.state.submerged_volume;metrics.slick_speed=math.abs(slick.velocity.x);metrics.grip_speed=math.abs(grip.velocity.x)
            local lines={"Physics Lib public API demo","simulation_seconds="..age}
            for k,v in pairs(metrics) do lines[#lines+1]=k.."="..tostring(v) end
            lines[#lines+1]="completed=true"
            assert(nc.files.write("samples.csv",table.concat(rows,"\n")))
            assert(nc.files.write("report.txt",table.concat(lines,"\n")))
            print("PHYSICS_LIB_DEMO completed server simulation; report.txt and samples.csv saved")
            nc.ui.label("result","Физический опыт завершён. report.txt и samples.csv сохранены. R — повторить.","top_right",30,0)
            reported=true
        end
    end
}
