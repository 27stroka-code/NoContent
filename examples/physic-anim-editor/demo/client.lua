local prefix="physicanim_demo."
local subjects={{x=-.85,prefab="card",material="cardboard"},{x=.85,prefab="clay",material="clay"}}
local axes={x=1,y=2,z=3}
local configured=false
local strikerMaterial="physicanim_demo:hollow_steel"
local visual=nc.physics_visual.new({{event="impact",material=strikerMaterial,
    signal={field="normal_impulse",full=32},
    layers={{kind="dust",count=6,size=.09,lifetime=.28,opacity=.55,color={.80,.69,.52},
        outward=.45,rise=.2,spread={.45,.35,.28},drag=1.7,gravity=.5,expansion=1.2}}}},"Medium")
local function orientation(r)
    local x,y,z=math.rad(r[1])*.5,math.rad(r[2])*.5,math.rad(r[3])*.5
    local cx,sx,cy,sy,cz,sz=math.cos(x),math.sin(x),math.cos(y),math.sin(y),math.cos(z),math.sin(z)
    return cx*cy*cz+sx*sy*sz,sx*cy*cz-cx*sy*sz,cx*sy*cz+sx*cy*sz,cx*cy*sz-sx*sy*cz
end
local function pose(subject,outputs)
    local p,r={0,0,0},{0,0,0}
    local channels={}
    for _,out in ipairs(outputs) do
        local t=out.target
        if t.kind=="translation" then p[axes[t.axis]]=out.value
        elseif t.kind=="rotation" then r[axes[t.axis]]=out.value
        elseif nc.physics_visual.model_pose then
            local key=t.kind..":"..t.name
            local channel=channels[key] or {kind=t.kind,name=t.name,vector={0,0,0}}
            channel.vector[t.kind=="morph" and 1 or axes[t.axis]]=out.value
            channels[key]=channel
        end
    end
    for key,channel in pairs(subject.channels or {}) do
        if not channels[key] then nc.physics_visual.model_pose(subject.visual,channel.kind,channel.name) end
    end
    for key,channel in pairs(channels) do
        local ok,err=nc.physics_visual.model_pose(subject.visual,channel.kind,channel.name,channel.vector)
        if not ok then
            subject.reported=subject.reported or {}
            if not subject.reported[key] then
                nc.diagnostics.log("WARN",channel.name..": "..err)
                subject.reported[key]=true
            end
            channels[key]=nil
        end
    end
    subject.channels=channels
    assert(nc.set_position(subject.visual,subject.x+p[1],1.66+p[2],-1.6+p[3]))
    assert(nc.set_rotation(subject.visual,orientation(r)))
end
local function recipe(filename,fallback)
    local source=nc.files.read(filename)
    if source then
        local result,err=Anim.decode(source)
        if result then
            for _,curve in ipairs(result.curves) do
                local kind=curve.target.kind
                if kind~="translation" and kind~="rotation" and
                   (kind=="scale" or not nc.physics_visual.model_pose) then
                    result,err=nil,"target_unavailable_for_indicator";break
                end
            end
            if result then return result end
        end
        nc.diagnostics.log("WARN",filename..": "..err)
    end
    return assert(Anim.decode(fallback))
end
local function spawn()
    for _,subject in ipairs(subjects) do
        subject.target=assert(nc.physics.create_body{
            prefab=prefix.."target",position={subject.x,.95,-1.6},material="physicanim_demo:"..subject.material})
        subject.visual=assert(nc.spawn(prefix..subject.prefab,subject.x,1.66,-1.6))
    end
end
local function configure()
    for i,subject in ipairs(subjects) do
        local spec=recipe(i==1 and "effect.json" or "clay.json",defaults[i])
        subject.player=assert(Anim.player(nc,spec,function(_,outputs)pose(subject,outputs)end,
            {entity=subject.target,quality="Medium",present=function(event)visual:present(event)end,
            inputs=function(id)return Anim.inputs(nc.physics.get_thermal(id) or {}) end}))
        pose(subject,{})
    end
end
local function launch()
    for _,subject in ipairs(subjects) do
        if subject.striker and nc.get_entity(subject.striker) then assert(nc.remove(subject.striker)) end
        subject.striker=assert(nc.physics.create_body{
            prefab=prefix.."striker",position={subject.x,.95,.9},material=strikerMaterial})
        assert(nc.physics.add_model(subject.striker,"core:rigid_body",
            {gravity_factor=0,linear_damping=0,sleeping=false,ccd=true}))
        assert(nc.physics.add_model(subject.striker,"core:impact",{}))
        assert(nc.physics.apply_impulse(subject.striker,{0,0,-32}))
    end
end
local function save()
    if not configured then return end
    local ids={}
    for _,s in ipairs(subjects) do ids[#ids+1]=s.target;ids[#ids+1]=s.visual;ids[#ids+1]=s.striker or 0 end
    assert(nc.files.write("targets.txt",table.concat(ids,",")))
end
local function reset()
    for _,s in ipairs(subjects) do
        s.player:reset()
        for _,id in ipairs({s.target,s.visual,s.striker}) do if nc.get_entity(id) then nc.remove(id) end end
        s.striker=nil
    end
    spawn();configure();save()
end
return {
    on_start=function()
        if not nc.materials.exists(strikerMaterial) then
            local volume=4/3*math.pi*.22^3
            assert(nc.materials.register{id=strikerMaterial,physics={density=4/volume,friction=0,restitution=0}})
        end
        for _,subject in ipairs(subjects) do
            local id="physicanim_demo:"..subject.material
            if not nc.materials.exists(id) then
                assert(nc.materials.register{id=id,physics={density=subject.material=="cardboard" and 430 or 1640,
                    friction=.35,restitution=0}})
            end
        end
        local saved=nc.files.read("targets.txt")
        local ids={}
        if saved then for id in saved:gmatch("%d+") do ids[#ids+1]=tonumber(id) end end
        if #ids==6 and nc.get_entity(ids[1]) and nc.get_entity(ids[2]) and nc.get_entity(ids[4]) and nc.get_entity(ids[5]) then
            for i,subject in ipairs(subjects) do
                subject.target,subject.visual=ids[i*3-2],ids[i*3-1]
                subject.striker=ids[i*3]>0 and ids[i*3] or nil
            end
        else spawn() end
        configure()
        configured=true
        save()
        assert(nc.camera.set_mode{experimental_version=0,mode="fixed",body_control=false,
            position={1.7,2.3,2.65},target={0,1.37,-1.5}})
        assert(nc.input.register_action("launch",{default_key="N",consume=true}))
        assert(nc.input.register_action("reset",{default_key="R",consume=true}))
        nc.events.on("action:launch",function(e)if e.data.phase=="pressed" then launch() end end)
        nc.events.on("action:reset",function(e)if e.data.phase=="pressed" then reset() end end)
    end,
    on_update=function(dt)
        if configured then for _,subject in ipairs(subjects) do subject.player:update(dt) end end
    end,
    on_save=save,
}
