local wall,visual,shot,player,report
local nextCase=1
local liveBench=fixture.thermal~=nil
local mapping,wallModel,heatCursor,thermalReady,newWall
local axes={x=1,y=2,z=3}
local function orientation(r)
    local x,y,z=math.rad(r[1])*.5,math.rad(r[2])*.5,math.rad(r[3])*.5
    local cx,sx,cy,sy,cz,sz=math.cos(x),math.sin(x),math.cos(y),math.sin(y),math.cos(z),math.sin(z)
    return cx*cy*cz+sx*sy*sz,sx*cy*cz-cx*sy*sz,cx*sy*cz+sx*cy*sz,cx*cy*sz-sx*sy*cz
end
local function dust(lifetime)
    return nc.physics_visual.new({{event=recipeEvent,signal={field="physicanim_dust",full=1},
        layers={{kind="dust",count=20,size=.12,lifetime=lifetime,opacity=.55,color={.74,.71,.67},
            outward=.4,rise=.3,spread={.45,.35,.4},drag=1.7,gravity=.5,expansion=1.3}}}},"Medium")
end
local active={}
local function pose(_,outputs)
    local pos,rot,named={0,0,0},{0,0,0},{}
    for _,out in ipairs(outputs) do
        local t=out.target
        if t.kind=="translation" then pos[axes[t.axis]]=out.value
        elseif t.kind=="rotation" then rot[axes[t.axis]]=out.value
        else
            local key=t.kind..":"..t.name
            local channel=named[key] or {kind=t.kind,name=t.name,value={0,0,0}}
            channel.value[axes[t.axis]]=out.value
            named[key]=channel
        end
    end
    for key,channel in pairs(active) do
        if not named[key] then nc.physics_visual.model_pose(visual,channel.kind,channel.name) end
    end
    for key,channel in pairs(named) do
        local ok,err=nc.physics_visual.model_pose(visual,channel.kind,channel.name,channel.value)
        if not ok and err~="visual_model_unavailable" then report(err) end
        if not ok then named[key]=nil end
    end
    active=named
    local base=fixture.visual_position
    nc.set_position(visual,base[1]+pos[1],base[2]+pos[2],base[3]+pos[3])
    nc.set_rotation(visual,orientation(rot))
end
local function launch()
    if shot and nc.get_entity(shot) then nc.remove(shot) end
    if mapping and player then player:reset() end
    local spec=fixture.shots[nextCase]
    shot=assert(nc.physics.create_body{prefab=prefix.."shot"..nextCase,position=spec.position,material=spec.material})
    if spec.mass then assert(nc.entity.set_material_overrides(shot,{physics={mass=spec.mass}})) end
    assert(nc.set_rotation(shot,orientation(spec.euler)))
    assert(nc.physics.add_model(shot,"core:rigid_body",{gravity_factor=0,linear_damping=0,sleeping=false,ccd=true}))
    assert(nc.physics.add_model(shot,"core:impact",{}))
    if liveBench then
        local t=fixture.thermal
        assert(nc.physics.set_thermal(shot,t.projectile_k,t.specific_heat))
    end
    local mass=assert(nc.physics.get_body(shot)).mass
    local v=spec.velocity
    assert(nc.physics.apply_impulse(shot,{mass*v[1],mass*v[2],mass*v[3]}))
    nextCase=nextCase%#fixture.shots+1
end
local function updateBenchHeat()
    if not thermalReady then
        if newWall or not nc.physics.get_thermal(wall) then
            local t=fixture.thermal
            local ok,reason=nc.physics.set_thermal(wall,t.wall_k,t.specific_heat)
            if not ok then report(reason);return end
        end
        thermalReady=true
    end
    if not shot or not heatCursor then return end
    for _,event in ipairs(nc.physics.results(heatCursor)) do
        heatCursor=event.sequence
        if event.kind=="impact" and event.entity==shot and event.other==wall then
            assert(nc.physics.link_heat(wall,shot,fixture.thermal.conductance))
            heatCursor=nil
            return
        end
    end
end

local function liveInputs(_,event)
    if not wallModel then
        for _,item in ipairs(nc.physics.get_instances()) do
            if item.entity==wall and item.model==fixture.target.damage_model then
                wallModel=item.handle
                break
            end
        end
    end
    local damage=wallModel and nc.physics.get_model(wallModel)
    local targetThermal=nc.physics.get_thermal(wall)
    local projectile=event.entity==wall and event.other or event.entity
    local projectileThermal=nc.physics.get_thermal(projectile)
    local body=nc.physics.get_body(projectile)
    local velocity=body and body.velocity
    return {
        wall_damage=damage and damage.state.max_damage,
        wall_temperature=targetThermal and targetThermal.temperature_k,
        projectile_temperature=projectileThermal and projectileThermal.temperature_k,
        projectile_velocity_x=velocity and velocity.x,
        projectile_velocity_y=velocity and velocity.y,
        projectile_velocity_z=velocity and velocity.z,
    }
end
local reported={}
report=function(reason)
    if not reported[reason] then
        reported[reason]=true
        nc.diagnostics.log("WARN","PhysicAnim: "..reason)
    end
end
return {
    on_start=function()
        if not nc.physics_visual.model_pose then report("Rendering update required.");return end
        for _,entry in ipairs(nc.physics.get_snapshot().bodies) do
            if entry.prefab==prefix.."target" then wall=entry.entity
            elseif entry.prefab==prefix.."visual" then visual=entry.entity
            elseif entry.prefab:find(prefix.."shot",1,true)==1 then nc.remove(entry.entity) end
        end
        if not wall then
            newWall=true
            local t=fixture.target
            wall=assert(nc.physics.create_body{prefab=prefix.."target",position=t.position,material=t.material})
            if t.damage_model then wallModel=assert(nc.physics.add_model(wall,t.damage_model,t.damage_parameters)) end
        end
        if not visual then
            local p=fixture.visual_position
            visual=assert(nc.spawn(prefix.."visual",p[1],p[2],p[3]))
        end
        local source=nc.files.read("effect.json")
        local recipe,err=Anim.decode(source or encodedRecipe)
        if not recipe then
            report(err)
            if source then recipe=assert(Anim.decode(encodedRecipe)) end
        end
        if recipe then
            mapping=recipe.version==3
            local effects=dust(recipe.fx_duration or .5)
            player,err=Anim.player(nc,recipe,pose,{entity=not recipe.publisher and wall or nil,quality="High",on_missing=report,
                inputs=recipe.event=="thermal" and nc.physics.get_thermal or mapping and liveInputs or nil,
                present=function(e,sample,targets)
                    for i,t in ipairs(targets) do
                        if t.kind=="dust" and sample[i]>0 then
                            e.values.physicanim_dust=sample[i]
                            effects:present(e)
                        end
                    end
                end})
            if not player then report(err) end
        end
        local camera=fixture.camera
        assert(nc.camera.set_mode{experimental_version=0,mode="fixed",body_control=false,
            position=camera.position,target=camera.target})
        assert(nc.input.register_action("launch",{default_key="N",consume=true}))
        assert(nc.events.on("action:launch",function(e)
            if e.data.phase=="pressed" then
                launch()
                if liveBench then heatCursor=0 end
            end
        end))
        assert(nc.input.register_action("reset",{default_key="R",consume=true}))
        assert(nc.events.on("action:reset",function(e)
            if e.data.phase=="pressed" then
                if shot and nc.get_entity(shot) then nc.remove(shot) end
                shot=nil
                heatCursor=nil
                nextCase=1
                if player then player:reset() end
            end
        end))
    end,
    on_update=function(dt)
        if liveBench and wall then updateBenchHeat() end
        if player then player:update(dt) end
    end,
}
