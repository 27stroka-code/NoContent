if nc.session.get_state().world_preset ~= 'no_floor.balance' then return {} end

local slab, cube, joint
local holding, finished, resetRequested = false, false, false
local lastGripTick, uiTime = -1, 0
local pivotY, slabY, exitY, exitEdge = 3.30, 3.00, 5.55, 5.55
local spawnX, spawnY, spawnZ = -.45, 3.25, .95

local function make(kind, x, y, z)
    return assert(nc.physics.create_body{prefab='no_floor.'..kind, position={x,y,z}})
end

local function drawStatus(goal)
    assert(nc.ui.widget('goal',goal,1,.88,.92,.96,1))
end

local function reset()
    holding, finished, resetRequested = false, false, false
    lastGripTick, uiTime = -1, 0
    for _, link in ipairs(nc.physics.get_joints()) do
        assert(nc.physics.remove_joint(link.handle))
    end
    for _, body in ipairs(nc.physics.get_snapshot().bodies) do
        assert(nc.remove(body.entity))
    end

    local pivot = make('pivot',0,pivotY,0)
    slab = make('slab',0,slabY,0)
    cube = make('counterweight',.15,slabY+.64,0)
    make('exit',exitEdge+1.85,exitY-.21,0)
    assert(nc.physics.add_model(slab,'core:rigid_body',{
        linear_damping=.08, angular_damping=.48, sleeping=false, ccd=true
    }))
    assert(nc.physics.add_model(cube,'core:rigid_body',{
        linear_damping=.15, angular_damping=.28, ccd=true
    }))
    joint = assert(nc.physics.create_joint{
        type='hinge', a=pivot, b=slab, axis={0,0,1},
        anchor_a={0,pivotY,0}, anchor_b={0,pivotY,0},
        minimum=-.38, maximum=.38
    })
    assert(nc.player.teleport(spawnX,spawnY,spawnZ))
    drawStatus('Подними край плиты, чтобы допрыгнуть до выхода.')
end

local function canGrip(player, load)
    local dx = load.position.x-player.eye.x
    local dy = load.position.y-player.eye.y
    local dz = load.position.z-player.eye.z
    local distance = math.sqrt(dx*dx+dy*dy+dz*dz)
    if distance < .01 or distance > 2.9 then return false end
    local direction = player.direction
    return dx*direction.x+dy*direction.y+dz*direction.z > distance*.86
end

local function pull(player, load)
    local dx, dz = player.direction.x, player.direction.z
    local facing = math.sqrt(dx*dx+dz*dz)
    if facing < .12 then return end
    local x = player.feet.x+1.28*dx/facing-load.position.x
    local z = player.feet.z+1.28*dz/facing-load.position.z
    if x*x+z*z > 3.6*3.6 or math.abs(load.position.y-player.feet.y)>2 then
        holding=false
        return
    end

    local tick=nc.physics.diagnostics().tick
    if tick==lastGripTick then return end
    lastGripTick=tick
    local fx, fz=2300*x-560*load.velocity.x,2300*z-560*load.velocity.z
    local force=math.sqrt(fx*fx+fz*fz)
    if force>1750 then fx,fz=fx*1750/force,fz*1750/force end
    assert(nc.physics.apply_force(cube,{fx,0,fz}))
end

local function action(name,key,perform)
    assert(nc.input.register_action(name,{default_key=key,consume=true}))
    assert(nc.events.on('action:'..name,function(e)
        if e.data.phase=='pressed' then perform() end
    end))
end

action('grip','E',function()
    if finished or not joint then return end
    if holding then
        holding=false
    else
        local load=nc.physics.get_body(cube)
        holding=load~=nil and canGrip(nc.player.get_state(),load)
    end
end)
action('reset','R',function() resetRequested=true end)

return {
    on_start=function()
        assert(nc.world.set_environment{replace_room=false, ambient=.16, fog_start=28, fog_end=40})
        assert(nc.ui.hud('ui/hud.json'))
        assert(nc.ui.widget('title','В КОМНАТЕ НЕТ ПОЛА',1,1,1,1,1))
        assert(nc.ui.widget('keys','E — взять / отпустить     R — начать заново',1,.75,.79,.82,1))
        reset()
    end,
    on_update=function(dt)
        local player=nc.player.get_state()
        if resetRequested or player.feet.y<.8 then
            reset()
            return
        end
        if finished then return end

        local p=player.feet
        if player.grounded and p.x>exitEdge+.12 and p.x<exitEdge+3.7 and
           math.abs(p.z)<1.6 and math.abs(p.y-exitY)<.12 then
            finished,holding=true,false
            drawStatus('Выбрался. Пол всё ещё не появился.')
            print('[NO_FLOOR] exit reached')
            return
        end

        local load=nc.physics.get_body(cube)
        if holding and load and not player.cursor then pull(player,load) end
        uiTime=uiTime+dt
        if uiTime<.10 then return end
        uiTime=0
        if load and load.position.y<1.3 then
            drawStatus('Противовес упал. R — вернуть его на плиту.')
        elseif holding then
            drawStatus('Противовес в захвате. E — отпустить.')
        elseif load and canGrip(player,load) then
            drawStatus('E — взять противовес')
        else
            drawStatus('Подними край плиты, чтобы допрыгнуть до выхода.')
        end
    end
}
