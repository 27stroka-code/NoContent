-- ULTRAKILL movement / weapon sandbox. No enemy spawner or autonomous waves.
local active=false
local remoteActive=false
local remoteGeneration,remoteEvent=0,0
local remoteRequestReady={0,0,0}
local remoteSecondary=false
local remoteZoom=false
local remoteHeld=false
local remotePunchUntil=0
local baseSpeed=assert(nc.settings.get("speed"))
local speed=baseSpeed*1.35
local stamina,weapon,rail,charge=3,1,0,0
local cooldown={0,0,0}
local PIERCER_SHOT_INTERVAL=.49
local PIERCER_CHARGED_COOLDOWN=2.5
local SHOTGUN_SHOT_INTERVAL=1.7
local RAIL_RECHARGE=10
local wheel=0
local offhandSelecting=false
local particleInterval=.03
local shotgunSmokeAge,shotgunSmokeNext=nil,.42
local chargingPiercer=false
local chargeShakeAge=0
local cooldownDuration={PIERCER_SHOT_INTERVAL,SHOTGUN_SHOT_INTERVAL,.8}
local dashTime,dashX,dashZ,slideTime,wallCooldown=0,0,0,0,0
local groundDashArmed,dashJumpMomentum=false,false
local LANDING_INERTIA_WINDOW=.5
local INERTIA_JUMP_RETAIN=.75
local landingInertiaTime,inertiaEnergy,inertiaAirborne=0,0,false
local punchReady=0
local parryUntil,parryUsed=0,false
local wallJumps,clock,hudTime,particleTime,airTime=3,0,0,0,0
local previous={}
local sliding,slamming=false,false
local slideX,slideZ=0,-1
local SLIDE_STEERING_ANGLE=math.rad(15)
local JUMP_SPEED=9.3*math.sqrt(1.7*1.3) -- Additional height x1.3 over the previous x1.7 profile.
local models={"ultrakill.revolver","ultrakill.shotgun","ultrakill.railgun"}
local icons={"revolver","shotgun","railgun"}
local pellets,cores={},{}
-- World-frame translations keep simulated pellets aligned with native geometry.
if nc.world.origin_version==1 then
    assert(nc.events.on("world:origin_shift",function(e)
        for _,pellet in ipairs(pellets)do local p=pellet.position;p.x=p.x-e.data.dx;p.y=p.y-e.data.dy;p.z=p.z-e.data.dz end
    end))
end
local pelletSerial=0
local PELLET_RADIUS=.1
local function drawPellet(pellet,remove)
    local a,d=pellet.position,pellet.direction
    return nc.ui.projectile(pellet.id,remove and "" or pellet.boosted and "ultrakill.pellet_boosted" or "ultrakill.pellet",a.x,a.y,a.z,d.x,d.y,d.z)
end
local explode
local function clamp(x,a,b)return math.max(a,math.min(b,x))end
local function resetInertia()landingInertiaTime=0;inertiaEnergy=0;inertiaAirborne=false end
local function excessEnergy(vx,vz)return math.max(0,(vx*vx+vz*vz-speed*speed)*.5)end
local function label(id,text,anchor,hold,fade)return nc.ui.label(id,text,anchor or "center",hold or 0,fade or 0)end
local function widget(id,text,value,r,g,b,alpha)return assert(nc.ui.widget(id,text or "",value or 1,r or 1,g or 1,b or 1,alpha or 1))end
local function effect(kind,p,r,g,b)return nc.ui.effect(kind,p.x,p.y,p.z,r,g,b)end
local function sound(name,volume)nc.ui.sound("audio/"..name..".wav",volume or .55)end
local function beam(a,b,r,g,blue,width,life)nc.ui.beam(a.x,a.y,a.z,b.x,b.y,b.z,r,g,blue,width or .012,life or .06)end
local function rayFrom(a,d,range,ignore)return nc.world.raycast_from(a.x,a.y,a.z,d.x,d.y,d.z,range,ignore or 0)end
local function hud()
    if not active then return end
    local p=nc.player.get_state();widget("hp","+"..math.ceil(p.health),1,1,1,1);widget("health","",p.health/100,1,.04,.07)
    for i=0,2 do widget("stamina"..i,"",clamp(stamina-i,0,1),.02,.8,1)end
    for i,id in ipairs(icons)do widget(id,"",1,.05,.85,1,i==weapon and 1 or 0)end
    local ready=clamp(1-rail/RAIL_RECHARGE,0,1)
    widget("rail_charge","",ready,.05,.85,1);widget("charge_icon","",1,.05,.85,1,rail>0 and .5 or 1)
end
local function leave()
    if remoteZoom then remoteZoom=false;nc.minecraft.command("zoom","",1)end
    resetInertia()
    remoteHeld=false;remotePunchUntil=0;offhandSelecting=false
    shotgunSmokeAge=nil
    active=false;groundDashArmed=false;dashJumpMomentum=false;chargingPiercer=false;chargeShakeAge=0;nc.player.reset_motion();nc.ui.equip_model("");nc.ui.equip_slot("left","");nc.ui.hud("")
    for id in pairs(cores)do nc.remove(id)end;cores={};pellets={}
    effect("clear",{x=0,y=0,z=0},0,0,0);label("intro","")
end
local function enter()
    resetInertia()
    local ok,err=nc.player.configure_motion(baseSpeed,18,.7)
    if not ok then nc.ui.notify("Cannot enable movement: "..tostring(err));return end
    assert(nc.player.configure_controller(24));assert(nc.ui.equip_model(models[1]));assert(nc.ui.hud("ui/hud.json"))
    active=true;stamina=3;weapon=1;rail=0;charge=0;wheel=0;chargingPiercer=false;chargeShakeAge=0;cooldown={0,0,0}
    wallJumps=3;wallCooldown=0;dashTime=0;slideTime=0;airTime=0;previous={};slamming=false;sliding=false;slideX=0;slideZ=-1
    groundDashArmed=false;dashJumpMomentum=false;punchReady=0;parryUntil=0;parryUsed=false
    label("intro","");hud();sound("equip",.35)
end
local function impact(ray,p,strength,dx,dy,dz,sourceWeapon)
    if not ray then return end
    if ray.hit then
        if (sourceWeapon or weapon)==1 then local n=ray.normal or {x=0,y=0,z=0};effect("revolver_hit",{x=ray.position.x+n.x*.025,y=ray.position.y+n.y*.025,z=ray.position.z+n.z*.025},1,213/255,108/255)
        elseif (sourceWeapon or weapon)==2 then
            local n=ray.normal or {x=0,y=0,z=0}
            local hit={x=ray.position.x+n.x*.035,y=ray.position.y+n.y*.035,z=ray.position.z+n.z*.035}
            effect("shotgun_sparks",hit,1,1,1);effect("shotgun_smoke",hit,.48,.48,.48)
        else effect("sparks",ray.position,.7,.8,1)end
    end
    if ray.entity and cores[ray.entity]then cores[ray.entity].impact=true;cores[ray.entity].boosted=true;return end
    if not ray.entity then return end
    local body=nc.get_entity(ray.entity)
    if body and body.dynamic then
        nc.apply_impulse(ray.entity,dx*strength,dy*strength,dz*strength)
    end
end
local function blast(origin,p,boosted,radius)
    effect("flash",origin,1,.45,.08);effect("sparks",origin,1,.65,.1);sound("explosion",.65)
    for _,other in ipairs(nc.world.query_radius(origin.x,origin.y,origin.z,radius) or {})do
        local target=nc.get_entity(other)
        if target and target.dynamic then
            local dx,dy,dz=target.position.x-origin.x,target.position.y-origin.y,target.position.z-origin.z;local d=math.sqrt(dx*dx+dy*dy+dz*dz)
            if d<radius and d>.05 then local f=350*(1-d/radius)/d;nc.apply_impulse(other,dx*f,math.max(dy,.25)*f,dz*f)end
        end
    end
    local dx,dy,dz=p.position.x-origin.x,p.position.y-origin.y,p.position.z-origin.z;local d=math.sqrt(dx*dx+dy*dy+dz*dz)
    if d<radius and dashTime<=0 then
        local f=900*(1-d/radius)/math.max(.3,d);nc.player.apply_impulse(dx*f,math.max(dy,.25)*f,dz*f);nc.player.change_health(-40*(1-d/radius))
    end
end
explode=function(id,body,p)
    local boosted=cores[id] and cores[id].boosted;cores[id]=nil;nc.remove(id)
    blast(body.position,p,boosted,boosted and 4.5 or 3)
end
local function updateProjectiles(dt,p)
    local shotgunHit=nil
    for i=#pellets,1,-1 do
        local pellet=pellets[i];pellet.life=pellet.life-dt
        local d=pellet.direction;local distance=pellet.speed*dt
        local a=pellet.position
        local ray=nc.world.spherecast_from(a.x,a.y,a.z,d.x,d.y,d.z,distance,PELLET_RADIUS)
        if ray then
            if ray.hit then
                local n=ray.normal or {x=0,y=0,z=0}
                pellet.position={x=ray.position.x+n.x*.12,y=ray.position.y+n.y*.12,z=ray.position.z+n.z*.12}
                if pellet.boosted then blast(pellet.position,p,true,3)
                else
                    impact(ray,p,18,d.x,d.y,d.z,2)
                    -- One shared light for the impact cluster; pellet count never multiplies its brightness.
                    shotgunHit=shotgunHit or pellet.position
                end
                pellet.life=0
            else pellet.position=ray.position end
        end
        if pellet.life<=0 then drawPellet(pellet,true);table.remove(pellets,i)
        else drawPellet(pellet,false)end
    end
    if shotgunHit then effect("shotgun_hit",shotgunHit,1,213/255,108/255)end
    for id,core in pairs(cores)do
        core.age=core.age+dt
        if core.impact or core.age>3 then local body=nc.get_entity(id);if body then explode(id,body,p)else cores[id]=nil end;break end
    end
end
local function shoot(p,alternate)
    if cooldown[weapon]>1e-9 or (weapon==3 and rail>1e-9)then return end
    cooldownDuration[weapon]=weapon==1 and (alternate and PIERCER_CHARGED_COOLDOWN or PIERCER_SHOT_INTERVAL) or weapon==2 and SHOTGUN_SHOT_INTERVAL or .8
    cooldown[weapon]=cooldownDuration[weapon]
    if weapon==3 then rail=RAIL_RECHARGE;hud() end
    nc.ui.play_animation("right",alternate and weapon~=3 and "alternate" or "fire")
    local horizontal=math.max(.01,math.sqrt(p.direction.x^2+p.direction.z^2))
    local rx,rz=-p.direction.z/horizontal,p.direction.x/horizontal
    local muzzle={x=p.eye.x+p.direction.x*.65+rx*.22,y=p.eye.y+p.direction.y*.65-.12,z=p.eye.z+p.direction.z*.65+rz*.22}
    if weapon==1 then effect("revolver_muzzle",muzzle,1,213/255,108/255)end
    if weapon==2 then effect("shotgun_muzzle",muzzle,1,213/255,108/255)end
    sound(weapon==3 and "rail" or icons[weapon],weapon==2 and .65 or .5)
    if weapon==2 then
        if not alternate then shotgunSmokeAge=0;shotgunSmokeNext=.42 end
        if alternate then
            local n=0;for _ in pairs(cores)do n=n+1 end
            if n<2 then local spawn=rayFrom(p.eye,p.direction,.8)
                if spawn and not spawn.hit then local id=nc.spawn("ultrakill.core",muzzle.x,math.max(.2,muzzle.y),muzzle.z)
                    if id then cores[id]={age=0};local s=12+charge*9;nc.set_velocity(id,p.direction.x*s,p.direction.y*s+2,p.direction.z*s)end
                end
            end
        else for i=1,12 do
            local angle=i*2.399963;local spread=math.sqrt(i/12)*.075
            local x=p.direction.x+rx*math.cos(angle)*spread;local y=p.direction.y+math.sin(angle)*spread;local z=p.direction.z+rz*math.cos(angle)*spread
            local len=math.sqrt(x*x+y*y+z*z)
            if #pellets<48 then pelletSerial=pelletSerial+1;pellets[#pellets+1]={id="pellet"..pelletSerial,position={x=p.eye.x,y=p.eye.y,z=p.eye.z},direction={x=x/len,y=y/len,z=z/len},speed=65+math.random()*20,life=1.5}end
        end end
    else
        local origin=p.eye;local ignored=0;local remaining=128;local last=nil
        for _=1,(weapon==3 and 16 or alternate and 3 or 1)do
            local ray=rayFrom(origin,p.direction,remaining,ignored);if not ray then break end
            last=ray.position;impact(ray,p,weapon==3 and 220 or alternate and 100 or 40,p.direction.x,p.direction.y,p.direction.z)
            if not ray.entity or cores[ray.entity]then break end
            remaining=remaining-ray.distance-.02;if remaining<=.01 then break end
            ignored=ray.entity;origin={x=last.x+p.direction.x*.02,y=last.y+p.direction.y*.02,z=last.z+p.direction.z*.02}
        end
        if last then beam(muzzle,last,weapon==3 and .1 or 1,weapon==3 and .7 or 1,1,weapon==3 and .065 or alternate and .025 or .012,weapon==3 and .2 or .08)end
    end
end
for name,key in pairs({toggle="V",one="1",two="2",three="3",restart="R",offhand_select="Z"})do assert(nc.input.register_action(name,{default_key=key}))end
assert(nc.events.on("action:offhand_select",function(e)offhandSelecting=e.data.phase~="released" end))
assert(nc.events.on("action:toggle",function(e)
    if e.data.phase~="pressed"then return end
    local mc=nc.minecraft.get_state()
    if mc and mc.attached then
        if mc.screen then return end
        if not mc.companion then nc.minecraft.command("companion","",1);nc.ui.notify("ULTRAKILL: серверный компонент ещё не подключён. После установки перезапусти Minecraft; подключение к миру согласуется автоматически.");return end
        if mc.capabilities==0 then nc.ui.notify("Сервер не выдал способности ULTRAKILL. Нужно разрешение администратора.");return end
        nc.minecraft.command("ultrakill","",mc.ultrakill and 0 or 1)
    elseif active then leave()else enter()end
end))
local function selectWeapon(index)
    if not active or weapon==index then return end
    if remoteActive then if nc.minecraft.get_state().screen then return end;end
    weapon=index;shotgunSmokeAge=nil;charge=0;chargingPiercer=false;chargeShakeAge=0;nc.ui.equip_model(models[index]);hud();sound("equip",.3)
end
for index,name in ipairs({"one","two","three"})do
    assert(nc.events.on("action:"..name,function(e)if e.data.phase=="pressed"then selectWeapon(index)end end))
end
assert(nc.events.on("input:scroll",function(e)
    if not active then return end
    if remoteActive and offhandSelecting then wheel=0;return end
    local p=nc.player.get_state();if not p or p.cursor then wheel=0;return end
    wheel=wheel+(e.data.y or 0)
    local steps=wheel>=0 and math.floor(wheel) or math.ceil(wheel)
    wheel=wheel-steps
    if steps~=0 then selectWeapon((weapon-1-steps)%#models+1)end
end))
local function tryProjectileParry(p)
    if parryUsed or clock>parryUntil or p.cursor then return end
    for _,pellet in ipairs(pellets)do
        local dx,dy,dz=pellet.position.x-p.eye.x,pellet.position.y-p.eye.y,pellet.position.z-p.eye.z;local distance=math.sqrt(dx*dx+dy*dy+dz*dz)
        if not pellet.boosted and distance>.001 and distance<3+PELLET_RADIUS and dx*p.direction.x+dy*p.direction.y+dz*p.direction.z>distance*.7 then
            local sight=rayFrom(p.eye,{x=dx/distance,y=dy/distance,z=dz/distance},math.max(.001,distance-PELLET_RADIUS))
            if sight and not sight.hit then pellet.boosted=true;pellet.direction={x=p.direction.x,y=p.direction.y,z=p.direction.z};pellet.speed=120;pellet.life=1.5;drawPellet(pellet,false);parryUsed=true;break end
        end
    end
end
assert(nc.events.on("action:use",function(e)
    if active and e.data.phase=="pressed" and clock>=punchReady then
        if remoteActive then if not nc.minecraft.get_state().screen then nc.minecraft.command("attack","punch",0);punchReady=clock+.55 end;return end
        local p=nc.player.get_state();if p and not p.cursor then
            punchReady=clock+.55;parryUntil=clock+.18;parryUsed=false
            nc.ui.equip_slot("left","ultrakill.feedbacker");nc.ui.play_animation("left","punch")
            sound("punch",.4)
            tryProjectileParry(p)
            local ray=nc.world.raycast(2.5)
            if ray and ray.hit then
                effect("sparks",ray.position,.3,.8,1)
                local body=ray.entity and nc.get_entity(ray.entity)
                if body and body.dynamic then
                    local v=body.velocity;local moving=v.x*v.x+v.y*v.y+v.z*v.z>1
                    local parried=not body.grounded and moving
                    if parried then
                        local speed=clamp(math.sqrt(v.x*v.x+v.y*v.y+v.z*v.z)*1.5,25,45)
                        nc.set_velocity(ray.entity,p.direction.x*speed,p.direction.y*speed,p.direction.z*speed)
                        if cores[ray.entity]then cores[ray.entity].boosted=true;cores[ray.entity].impact=false;cores[ray.entity].age=0 end
                    else nc.apply_impulse(ray.entity,p.direction.x*160,(p.direction.y+.3)*160,p.direction.z*160)end
                end
            end
        end
    end
end))
assert(nc.events.on("action:restart",function(e)if active and e.data.phase=="pressed" and not remoteActive then leave();enter()end end))
-- Retained prefab IDs only migrate old arena saves; new sessions spawn no enemies.
assert(nc.events.on("entity:spawn",function(e)if e.data.restored then nc.remove(e.entity)end end))
assert(nc.events.on("physics:contact_begin",function(e)local core=cores[e.entity];if core and core.age>.06 then core.impact=true end end))
local function remoteStep(mc,dt)
    clock=clock+dt
    if mc.generation~=remoteGeneration then
        label("intro","")
        if active then leave()end
        remoteActive=false;remoteGeneration=mc.generation;remoteEvent=0;remoteRequestReady={0,0,0};remoteSecondary=false
    end
    if not mc.ultrakill then
        if remoteActive then leave();remoteActive=false end
        return
    end
    if not remoteActive then
        if active then leave()end
        enter();remoteActive=active;remoteEvent=mc.action_sequence;remoteRequestReady={clock,clock,clock}
    end
    if not active then return end
    stamina=mc.stamina
    for i=1,3 do cooldown[i]=math.max(0,cooldown[i]-dt)end
    local oldRail=rail;rail=math.max(0,rail-dt);if oldRail>0 and rail==0 then sound("rail_ready",.5)end
    local p=nc.player.get_state()
    local zoom=weapon==3 and p.secondary and not p.cursor
    if zoom~=remoteZoom then remoteZoom=zoom;nc.player.zoom(zoom and .55 or 1);nc.minecraft.command("zoom","",zoom and .55 or 1)end
    if mc.action_sequence>remoteEvent then
        remoteEvent=mc.action_sequence
        if mc.action=="punch" then
            nc.ui.equip_slot("left",mc.offhand and "ultrakill.feedbacker_hold" or "ultrakill.feedbacker");nc.ui.play_animation("left","punch");sound("punch",.4)
            remoteHeld=false;remotePunchUntil=clock+(mc.offhand and .18 or 1)
        elseif mc.action=="fire" or mc.action=="alternate" then
            local index=mc.action_weapon
            if index>=1 and index<=3 then
                if weapon==index then nc.ui.play_animation("right",mc.action=="alternate" and "alternate" or "fire")end
                sound(index==1 and "revolver" or index==2 and "shotgun" or "rail",.55)
                cooldown[index]=index==1 and (mc.action=="alternate" and 2.5 or .49) or index==2 and 1.7 or .8
                if index==3 then rail=10 end
                if index==2 then shotgunSmokeAge=0;shotgunSmokeNext=.42 end
            end
        end
    end
    if not p.cursor then
        if weapon~=3 and p.secondary and not remoteSecondary then
            charge=0;nc.minecraft.command("attack","charge_on",weapon)
            if weapon==1 then chargingPiercer=true;nc.ui.play_animation("right","charge")end
        end
        if weapon~=3 and p.secondary then charge=math.min(1,charge+dt/1.2)end
        if weapon~=3 and not p.secondary and remoteSecondary then
            if clock>=remoteRequestReady[weapon] and charge>=(weapon==1 and 1 or .5) then
                nc.minecraft.command("attack","alternate",weapon);remoteRequestReady[weapon]=clock+(weapon==1 and 2.5 or 1.7)
            else nc.minecraft.command("attack","charge_cancel",weapon)end
            charge=0;chargingPiercer=false
        end
        if p.primary and (weapon==3 or not p.secondary) and clock>=remoteRequestReady[weapon] and (weapon~=3 or rail==0)then
            nc.minecraft.command("attack","fire",weapon);remoteRequestReady[weapon]=clock+(weapon==1 and .49 or weapon==2 and 1.7 or 10)
        end
    end
    if mc.offhand then
        if clock>=remotePunchUntil and not remoteHeld then nc.ui.equip_slot("left","ultrakill.feedbacker_hold");nc.ui.play_animation("left","idle");remoteHeld=true end
    elseif remoteHeld then nc.ui.equip_slot("left","");remoteHeld=false end
    remoteSecondary=p.secondary and not p.cursor
    if shotgunSmokeAge then
        shotgunSmokeAge=shotgunSmokeAge+dt
        if weapon~=2 or shotgunSmokeAge>.80 then shotgunSmokeAge=nil
        elseif shotgunSmokeAge>=shotgunSmokeNext then
            for _,side in ipairs({"L","R"})do nc.ui.emit_smoke("right","BreechSmoke"..side,"textures/shotgun-smoke.png",.95,.95,.95)end
            shotgunSmokeNext=shotgunSmokeNext+.06
        end
    end
    hudTime=hudTime+dt;if hudTime>=1/30 then hudTime=0;hud()end
end
return {
    on_start=function()if nc.settings.get("intro")then label("intro","Чтобы перейти в режим ULTRAKILL, нажмите V","bottom_left",5,1.2)end end,
    on_fixed_update=function(dt)
        local mc=nc.minecraft.get_state()
        if mc and mc.attached then remoteStep(mc,dt);return end
        if remoteActive then leave();remoteActive=false end
        clock=clock+dt;if not active then return end
        local p=nc.player.get_state();if not p then return end
        if p.health<=0 then leave();nc.ui.notify("Режим завершён. Нажмите V, чтобы начать заново.");return end
        for i=1,3 do cooldown[i]=math.max(0,cooldown[i]-dt) end
        local oldRail=rail;rail=math.max(0,rail-dt);if rail<1e-9 then rail=0 end
        if oldRail>0 and rail==0 then sound("rail_ready",.5);hud()end
        wallCooldown=math.max(0,wallCooldown-dt)
        local vx,vy,vz=p.velocity.x,p.velocity.y,p.velocity.z
        local supported=p.grounded and vy<=.1
        local landed=supported and previous.grounded==false and airTime>=.1
        if p.grounded then wallJumps=3;airTime=0 else airTime=airTime+dt end
        if landed then
            resetInertia()
            if vx*vx+vz*vz>(speed*1.1)^2 then landingInertiaTime=LANDING_INERTIA_WINDOW;inertiaEnergy=excessEnergy(vx,vz)end
        elseif landingInertiaTime>0 then
            landingInertiaTime=math.max(0,landingInertiaTime-dt)
            if landingInertiaTime<=1e-9 then resetInertia()end
        end
        if landingInertiaTime>0 or inertiaAirborne then
            inertiaEnergy=excessEnergy(vx,vz)
            if inertiaEnergy<=1e-9 then resetInertia()end
        end
        if p.grounded and vy<=.1 then dashJumpMomentum=false end
        local wish=p.wish;local moving=wish.x^2+wish.z^2>.01
        if not p.cursor then
            if p.sprint and not previous.sprint and stamina>=1 then
                resetInertia()
                local x,z=wish.x,wish.z
                if not moving then local len=math.max(.01,math.sqrt(p.direction.x^2+p.direction.z^2));x=p.direction.x/len;z=p.direction.z/len end
                dashX=x;dashZ=z;dashTime=.2;stamina=stamina-1;slamming=false;dashJumpMomentum=false
                groundDashArmed=p.grounded and vy<=.1 and not p.jump;sound("dash",.35)
            end
            local wasSliding=sliding
            sliding=not dashJumpMomentum and not inertiaAirborne and p.crouched and p.grounded and (moving or vx*vx+vz*vz>4)
            if sliding then
                slideTime=slideTime+dt;local len=math.sqrt(vx*vx+vz*vz)
                local horizontal=math.sqrt(p.direction.x^2+p.direction.z^2)
                if not wasSliding then
                    if len>2 then slideX=vx/len;slideZ=vz/len
                    elseif horizontal>1e-6 then
                        slideX=p.direction.x/horizontal;slideZ=p.direction.z/horizontal
                        if wish.x*slideX+wish.z*slideZ<-.25 then slideX=-slideX;slideZ=-slideZ end
                    end
                end
                -- A/D are lateral input in the camera basis. Deflect from the
                -- stored slide course; holding a key never accumulates rotation.
                local strafe=horizontal>1e-6 and (wish.z*p.direction.x-wish.x*p.direction.z)/horizontal or 0
                local angle=strafe>.25 and SLIDE_STEERING_ANGLE or strafe<-.25 and -SLIDE_STEERING_ANGLE or 0
                local c,s=math.cos(angle),math.sin(angle)
                local x,z=slideX*c-slideZ*s,slideX*s+slideZ*c
                vx=x*math.max(14.4,len*.998);vz=z*math.max(14.4,len*.998);particleTime=particleTime+dt
                if particleTime>=particleInterval then particleTime=0;particleInterval=.022+math.random()*.018
                    for _,side in ipairs({-1,1})do effect("slide_sparks",{x=p.feet.x-z*.60*side+x*2.8,y=p.feet.y+.30,z=p.feet.z+x*.60*side+z*2.8},1,253/255,114/255)end
                    effect("slide_dust",{x=p.feet.x-x*.35,y=p.feet.y+.10,z=p.feet.z-z*.35},.015,.012,.01)
                    effect("slide_haze",p.eye,178/255,178/255,178/255)
                end
            elseif dashJumpMomentum or inertiaAirborne or landingInertiaTime>0 then
                -- Preserve actual horizontal momentum instead of lerping it
                -- back to walking speed. Air input only bends the trajectory.
                local h=math.sqrt(vx*vx+vz*vz)
                if moving and h>.01 then
                    local x,z=vx/h,vz/h;local dot=wish.x*x+wish.z*z
                    x=x+(wish.x-x*dot)*dt*1.5;z=z+(wish.z-z*dot)*dt*1.5
                    local n=math.sqrt(x*x+z*z);vx=x/n*h;vz=z/n*h
                end
                slideTime=0;particleTime=0
            else
                slideTime=0;particleTime=0;local k=1-math.exp(-(p.grounded and 30 or moving and 2.6 or 0)*dt)
                vx=vx+(wish.x*speed-vx)*k;vz=vz+(wish.z*speed-vz)*k
            end
            if p.crouched and not previous.crouched and not p.grounded and airTime>.1 then slamming=true;dashJumpMomentum=false;resetInertia()end
            if p.grounded then slamming=false end
            if slamming then vy=-60 end
            if dashTime>0 then dashTime=math.max(0,dashTime-dt);vx=dashX*29.7;vz=dashZ*29.7;vy=0 end
            if p.jump and not previous.jump then
                if p.grounded then vy=JUMP_SPEED
                    if dashTime>0 then
                        if groundDashArmed and stamina>=1 then
                            stamina=stamina-1;vx=dashX*29.7;vz=dashZ*29.7;dashJumpMomentum=true
                        else vx=wish.x*speed;vz=wish.z*speed end
                        dashTime=0;groundDashArmed=false
                    elseif landingInertiaTime>0 and inertiaEnergy>0 then
                        local horizontal=math.sqrt(vx*vx+vz*vz)
                        inertiaEnergy=excessEnergy(vx,vz)*INERTIA_JUMP_RETAIN
                        if horizontal>speed and inertiaEnergy>0 then
                            local retained=math.sqrt(speed*speed+2*inertiaEnergy)
                            vx=vx*retained/horizontal;vz=vz*retained/horizontal
                            inertiaAirborne=true
                        end
                        landingInertiaTime=0
                    end
                elseif airTime>.1 and wallCooldown<=0 and wallJumps>0 then
                    local n=p.wall_normal
                    if n and n.x*n.x+n.z*n.z>.5 then wallJumps=wallJumps-1;wallCooldown=.2;vx=n.x*9+wish.x*2;vz=n.z*9+wish.z*2;vy=JUMP_SPEED;slamming=false;dashJumpMomentum=false;resetInertia()end
                end
            end
            if p.secondary and weapon~=3 then
                charge=math.min(1.2,charge+dt)
                if weapon==1 and cooldown[weapon]<=1e-9 then
                    if not chargingPiercer or chargeShakeAge>=59 then nc.ui.play_animation("right","charge");chargeShakeAge=0 end
                    chargingPiercer=true;chargeShakeAge=chargeShakeAge+dt
                end
            elseif previous.secondary then
                if chargingPiercer then nc.ui.play_animation("right","idle");chargingPiercer=false;chargeShakeAge=0 end
                if charge>=.5 and weapon~=3 then shoot(p,true)end;charge=0
            end
            if p.primary and (not p.secondary or weapon==3)then shoot(p,false)end
        else
            resetInertia()
            if chargingPiercer then nc.ui.play_animation("right","idle");chargingPiercer=false;chargeShakeAge=0 end
            charge=0;sliding=false;slamming=false;dashTime=0;groundDashArmed=false;dashJumpMomentum=false
        end
        nc.player.configure_controller(dashTime>0 and 0 or 24)
        nc.player.zoom(not p.cursor and weapon==3 and p.secondary and .55 or 1)
        nc.player.set_velocity(clamp(vx,-40,40),clamp(vy,-80,30),clamp(vz,-40,40))
        tryProjectileParry(p)
        updateProjectiles(dt,p)
        if shotgunSmokeAge then
            shotgunSmokeAge=shotgunSmokeAge+dt
            if weapon~=2 or shotgunSmokeAge>.80 then shotgunSmokeAge=nil
            elseif shotgunSmokeAge>=shotgunSmokeNext then
                for _,side in ipairs({"L","R"})do nc.ui.emit_smoke("right","BreechSmoke"..side,"textures/shotgun-smoke.png",.95,.95,.95)end
                shotgunSmokeNext=shotgunSmokeNext+.06
            end
        end
        if not sliding and dashTime<=0 then stamina=math.min(3,stamina+dt*.7)end
        previous={sprint=p.sprint,jump=p.jump,secondary=p.secondary,crouched=p.crouched,grounded=supported}
        hudTime=hudTime+dt;if hudTime>=1/30 then hudTime=0;hud()end
    end,
    on_unload=leave
}
