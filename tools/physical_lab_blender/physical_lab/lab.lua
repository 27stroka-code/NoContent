local MOD="physical_lab"
local format=string.format
local function json(v)
    local kind=type(v)
    if kind=="number" then
        if v~=v or math.abs(v)==math.huge then error("non_finite_result") end
        return format("%.15g",v)
    end
    if kind=="string" then
        return '"'..v:gsub('[%z\1-\31\\"]',function(c)
            if c=='"' or c=='\\' then return '\\'..c end
            return format("\\u%04x",c:byte())
        end)..'"'
    end
    if kind=="boolean" then return tostring(v) end
    local parts={}
    if #v>0 then
        for i=1,#v do parts[i]=json(v[i]) end
        return "["..table.concat(parts,",").."]"
    end
    local keys={}
    for k in pairs(v) do keys[#keys+1]=k end
    table.sort(keys)
    for i,k in ipairs(keys) do parts[i]=json(k)..":"..json(v[k]) end
    return "{"..table.concat(parts,",").."}"
end

local function configureBody(name,spec,material)
    local id=assert(nc.physics.create_body{prefab=MOD.."."..name,position=spec.position,material=material})
    local q=spec.rotation
    assert(nc.set_rotation(id,q[1],q[2],q[3],q[4]))
    local overrides=spec.overrides
    if overrides and next(overrides) then assert(nc.entity.set_material_overrides(id,{physics=overrides})) end
    return id
end

local function withExtras(parameters,model)
    for k,v in pairs(setup.extra[model] or {}) do
        parameters[k]=v
    end
    return parameters
end

local function angularImpulse(body,omega)
    if omega[1]==0 and omega[2]==0 and omega[3]==0 then return end
    -- Convert the prescribed angular velocity to an impulse using Jolt's world
    -- inverse inertia. Jolt still integrates the body and resolves its contacts.
    local m=body.inverse_inertia
    local a,b,c,d,e,f,g,h,i=table.unpack(m)
    local det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g)
    assert(math.abs(det)>1e-18,"singular Jolt inertia")
    local x,y,z=omega[1],omega[2],omega[3]
    assert(nc.physics.apply_angular_impulse(body.entity,{
        ((e*i-f*h)*x+(c*h-b*i)*y+(b*f-c*e)*z)/det,
        ((f*g-d*i)*x+(a*i-c*g)*y+(c*d-a*f)*z)/det,
        ((d*h-e*g)*x+(b*g-a*h)*y+(a*e-b*d)*z)/det,
    }))
end

local material=MOD..":panel"
local hasMaterial=false
local function wallMaterial(multiplier)
    local base=assert(nc.materials.get(setup.wall.material))
    local phys=base.physics
    for _,key in ipairs({"young_modulus","fracture_energy","tensile_strength","compressive_strength"}) do
        if setup.wall[key]>0 then phys.mechanics[key]=setup.wall[key] end
    end
    for _,key in ipairs({"tensile_strength","compressive_strength"}) do
        if phys.mechanics[key] then phys.mechanics[key]=phys.mechanics[key]*multiplier end
    end
    local apply=hasMaterial and nc.materials.update or nc.materials.register
    assert(apply{id=material,physics=phys,visual={base_color={.56,.55,.53}}})
    hasMaterial=true
end

local index,shot,wall,current,elapsed,cursor,step=0,nil,nil,nil,0,0,0
local finished=false

local function startTrial()
    index=index+1
    if index>#setup.trials then
        assert(nc.files.write("done.txt",tostring(index-1)))
        finished=true
        return
    end
    local trial=setup.trials[index]
    local allow=not setup.chance_enabled or trial.roll<setup.chance
    wallMaterial(trial.strength)
    wall=configureBody("wall",setup.wall,material)
    if setup.wall.fixed_joint then
        local p=setup.wall.position
        local anchor=assert(nc.physics.create_body{prefab=MOD..".anchor",position={p[1],p[2]-4,p[3]},material="core:steel"})
        assert(nc.physics.create_joint{type="fixed",a=anchor,b=wall,anchor_a=p,anchor_b=p})
    end
    local p=withExtras({}, "damage")
    for key,v in pairs(setup.damage) do p[key]=v end
    local fracture=setup.wall.fracture and allow
    if fracture then
        p.fragment_pattern="edge_chips"
        for k,v in pairs(setup.fragments) do p[k]=v end
    else
        p.spall_threshold=0
    end
    assert(nc.physics.add_model(wall,fracture and "core:brittle_fracture" or "core:damage_accumulation",p))
    shot=configureBody("shot",setup.shot,setup.shot.material)
    assert(nc.physics.add_model(shot,"core:rigid_body",withExtras({
        gravity_factor=setup.gravity,linear_damping=0,angular_damping=0,ccd=true,sleeping=true,
    },"rigid")))
    if setup.air_density>0 then
        assert(nc.physics.add_model(shot,"core:aerodynamic_drag",withExtras({air_density=setup.air_density},"air")))
    end
    assert(nc.physics.add_model(shot,"core:impact",{}))
    local body=assert(nc.physics.get_body(shot))
    local v,k=setup.shot.velocity,body.mass*trial.speed
    assert(nc.physics.apply_impulse(shot,{v[1]*k,v[2]*k,v[3]*k}))
    angularImpulse(body,setup.shot.spin)
    if setup.shot.temperature>0 then assert(nc.physics.set_thermal(shot,setup.shot.temperature,setup.shot.specific_heat)) end
    local p,origin,n=body.position,setup.wall.position,setup.wall.normal
    local side=(p.x-origin[1])*n[1]+(p.y-origin[2])*n[2]+(p.z-origin[3])*n[3]
    current={index=index,inputs=trial,initial={shot_mass=body.mass,volume=body.volume,side=side<0 and -1 or 1,
        shot_velocity={v[1]*trial.speed,v[2]*trial.speed,v[3]*trial.speed},wall_thickness=setup.wall.size[3]},
        path={{0,body.position.x,body.position.y,body.position.z}},
        outcome="no_contact",passed=false,stopped=false,damage=0}
    elapsed,step=0,0
end

local function observe()
    for _,event in ipairs(assert(nc.physics.results(cursor))) do
        cursor=event.sequence
        if event.kind=="impact" and event.entity==shot and event.other==wall and not current.impact then
            current.impact=event
            current.impact_step=step
            local n,wallNormal=event.normal,setup.wall.normal
            local dot=n.x*wallNormal[1]+n.y*wallNormal[2]+n.z*wallNormal[3]
            local sign=dot*current.initial.side>0 and -1 or 1
            current.normal_inward={n.x*sign,n.y*sign,n.z*sign}
            if setup.chance_enabled then current.gameplay_allowed=setup.trials[index].roll<setup.chance end
            current.outcome="contact"
        elseif event.entity==wall and event.kind=="damage" and event.other==shot then
            current.damage=math.max(current.damage,event.values.max_damage)
            current.last_damage=event
            if current.impact and current.impact.tick==event.tick then current.impact_damage=event end
            if event.values.cracked==1 and current.outcome=="contact" then current.outcome="crack" end
        elseif event.entity==wall and (event.kind=="spall" or event.kind=="fracture") then
            current.fracture=event
            current.outcome=event.values.hole==1 and "opening" or "spall"
        elseif event.entity==wall and event.kind=="fracture_budget_exceeded" then
            current.budget=event
        end
    end
end

local function measure(final)
    local body=assert(nc.physics.get_body(shot))
    local p=body.position
    local pos,spec=setup.wall.position,setup.wall
    local dx,dy,dz=p.x-pos[1],p.y-pos[2],p.z-pos[3]
    local function project(a) return dx*a[1]+dy*a[2]+dz*a[3] end
    if current.impact and current.initial.side*project(spec.normal)<-spec.size[3]*.5 and
       math.abs(project(spec.right))<=spec.size[1]*.5 and math.abs(project(spec.up))<=spec.size[2]*.5 then
        current.passed=true
    end
    if #current.path<256 and (step%setup.path_stride==0 or final) then
        current.path[#current.path+1]={elapsed,p.x,p.y,p.z}
    end
    if final then
        local v=body.velocity
        current.final={position=p,velocity=v,spin=body.angular_velocity,rotation=body.rotation,time=elapsed,step=step}
        current.stopped=(v.x*v.x+v.y*v.y+v.z*v.z)<.15*.15
        if setup.shot.temperature>0 then current.thermal=assert(nc.physics.get_thermal(shot)) end
        current.end_bodies=nc.physics.get_snapshot().bodies
    end
end

return {
    on_start=function()
        local materials={}
        for _,m in ipairs(assert(nc.materials.list())) do
            materials[#materials+1]={id=m.id,physics=m.physics}
        end
        local models={}
        for _,name in ipairs(setup.models) do models[name]=assert(nc.physics.get_definition(name)) end
        assert(nc.files.write("catalog.json",json{materials=materials,models=models}))
    end,
    on_fixed_update=function(dt)
        if finished then return end
        if not current then
            startTrial()
            return
        end
        elapsed,step=elapsed+dt,step+1
        observe()
        local final=elapsed+1e-6>=setup.duration
        measure(final)
        if final then
            assert(nc.files.write(format("trial-%04d.json",index),json(current)))
            for _,body in ipairs(nc.physics.get_snapshot().bodies) do assert(nc.remove(body.entity)) end
            current=nil
        end
    end,
}
