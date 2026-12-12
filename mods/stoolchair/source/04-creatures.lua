-- Small explicit hunting FSM. All locomotion collides in Jolt.
local nextThink,thinkCursor=0,1
local function distance(a,b)local x,y,z=a.x-b.x,a.y-b.y,a.z-b.z;return math.sqrt(x*x+y*y+z*z)end
local function state(p,s,duration)if p.state~=s then announce("creature_state",{entity=p.entity_id or 0,state=s,kind=p.kind})end;p.state=s;p.untilTime=clock+(duration or 2)end
local function sight(a,b,ignore)
    local d=distance(a,b);if d>.01 and d<=16 then local hit=nc.world.raycast_from(a.x,a.y,a.z,(b.x-a.x)/d,(b.y-a.y)/d,(b.z-a.z)/d,d,ignore);return hit and(not hit.hit or hit.distance>d-.45)end
    return d<=.01
end
local function passable(x,y,z)
    local at=global({x=x,y=y,z=z});local gx,gy,gz=math.floor(at.x),math.floor(at.y+.1),math.floor(at.z)
    local n=nodes[key(math.floor(gx/8),math.floor(gz/8),levelAt(at.y))];if not n or not n.ready then return false end
    if gy<n.base or gy+1>n.base+4 then return false end
    local k=(gy-n.base+1)*64+gx-n.x*8+(gz-n.z*8)*8
    return not n.solid[k]and not n.solid[k+64]and n.solid[k-64]
end
local function routeNext(from,target)
    local sx,sz,tx,tz=math.floor(from.x),math.floor(from.z),math.floor(target.x),math.floor(target.z)
    local q,seen={{x=sx,z=sz}},{[sx..","..sz]=true};local head=1;local best,bestScore=nil,1e9
    while head<=#q and head<=80 do
        local at=q[head];head=head+1
        for _,d in ipairs({{1,0},{-1,0},{0,1},{0,-1}})do local x,z=at.x+d[1],at.z+d[2];local k=x..","..z
            if not seen[k]and math.abs(x-sx)<=10 and math.abs(z-sz)<=10 then
                seen[k]=true
                if passable(x,from.y,z)then local step=at.first or{x=x+.5,y=from.y,z=z+.5};local score=math.abs(tx-x)+math.abs(tz-z)
                if score<bestScore then best,bestScore=step,score end
                if x==tx and z==tz then return step end
                q[#q+1]={x=x,z=z,first=step}
                end
            end
        end
    end
    return best
end
local oldEnterAI=enter
enter=function()oldEnterAI();if not active then return end;local i=0;for _,p in pairs(props)do i=i+1;if i<=2 then p.alive=true;p.state="Idle";p.untilTime=clock+5+i;p.threat=.2 end end end
local function tickCreature(id,p,e,player,held)
    p.entity_id=id
    p.age=(p.age or 0)+.2;p.threat=math.max(0,(p.threat or 0)-.015)
    local position=e.position;local at={x=position.x,y=position.y+.8,z=position.z};local playerDistance=distance(position,player.feet or player.position)
    if id==held or id==seated or(p.quietUntil or 0)>clock then state(p,"Idle",1);return end
    if p.lastHealth and e.health<p.lastHealth then p.threat=1;p.lastKnown={x=player.eye.x,y=position.y,z=player.eye.z};state(p,"Hunt",7)end;p.lastHealth=e.health
    if playerDistance>16 then
        -- Coarse offscreen simulation: no path searches or repeated visibility rays.
        p.threat=p.threat*.98;if p.state=="Attack"then state(p,"Recover",3)end;nc.set_velocity(id,0,e.velocity.y,0);return
    end
    local target,targetId,best=nil,0,8
    for otherId,other in pairs(props)do local body=other.snapshot
        if otherId~=id and other.alive and other.kind~=p.kind and body and math.abs(body.position.y-position.y)<2 then local d=distance(position,body.position)
            if d<best and sight(at,{x=body.position.x,y=body.position.y+.75,z=body.position.z},id)then target,targetId,best=body.position,otherId,d end
        end
    end
    local toPlayer={x=player.eye.x-at.x,y=player.eye.y-at.y,z=player.eye.z-at.z};local lookDot=-(toPlayer.x*player.direction.x+toPlayer.y*player.direction.y+toPlayer.z*player.direction.z)/math.max(.01,playerDistance)
    local watched=lookDot>.45
    if not target and playerDistance<9 and(p.threat>.4 or hash(id,seed,17)%4==0)and sight(at,player.eye,id)then target=player.feet or player.position;targetId=0;best=playerDistance end
    for _,sound in ipairs(noiseEvents)do if not target and distance(position,sound)<sound.power then p.lastKnown={x=sound.x,y=position.y,z=sound.z};state(p,"Investigate",5);p.threat=math.min(1,p.threat+.12)end end
    if e.health<28 and(p.state=="Attack"or p.state=="Hunt")then state(p,"Retreat",3)end
    if target then p.lastKnown={x=target.x,y=target.y,z=target.z};p.targetId=targetId;p.seenAt=clock
        if best<1.5 and p.state~="Retreat"then state(p,"Attack",1)
        elseif p.state~="Retreat"and(not watched or targetId~=0 or p.threat>.7)then state(p,"Hunt",5)end
    end
    if not p.state then state(p,"Idle",2)end
    if p.state=="Attack"then
        if target and best<1.6 and clock>=(p.attackAt or 0)then
            p.attackAt=clock+.9;noise(position,6);nc.ui.sound("audio/break.wav",.1)
            if targetId==0 then nc.player.change_health(-9)else nc.damage_entity(targetId,24)end
        end
        if not target or best>1.8 then state(p,"Hunt",4)end
    elseif p.state=="Idle"and clock>(p.untilTime or 0)then state(p,"Patrol",4);p.lastKnown={x=position.x+(hash(id,math.floor(clock),21)%9)-4,y=position.y,z=position.z+(hash(id,math.floor(clock),25)%9)-4}
    elseif p.state=="Patrol"and clock>(p.untilTime or 0)then state(p,"Idle",.6)
    elseif(p.state=="Investigate"or p.state=="Hunt")and clock>(p.untilTime or 0)and(not p.seenAt or clock-p.seenAt>3)then state(p,"Recover",2)
    elseif p.state=="Retreat"and clock>(p.untilTime or 0)then state(p,"Recover",4)
    elseif p.state=="Recover"and clock>(p.untilTime or 0)then state(p,"Idle",2)end
    local moving=p.state=="Patrol"or p.state=="Investigate"or p.state=="Hunt"or p.state=="Retreat"
    if watched and p.state=="Patrol"and p.threat<.5 then moving=false end
    local vx,vz=0,0
    if moving and p.lastKnown then
        if clock>=(p.pathAt or 0)then
            p.pathAt=clock+.8;local destination=p.lastKnown
            if p.state=="Retreat"then destination={x=position.x+(position.x-destination.x)*2,y=position.y,z=position.z+(position.z-destination.z)*2}end
            p.nextStep=routeNext(position,destination)
        end
        if p.nextStep then local dx,dz=p.nextStep.x-position.x,p.nextStep.z-position.z;local length=math.sqrt(dx*dx+dz*dz);if length>.12 then local speed=p.state=="Hunt"and 3.8 or p.state=="Retreat"and 4.2 or 1.4;vx,vz=dx/length*speed,dz/length*speed;local yaw=math.atan(vx,vz);nc.set_rotation(id,math.cos(yaw/2),0,math.sin(yaw/2),0)end end
    end
    nc.set_velocity(id,vx,e.velocity.y,vz)
end
aiTick=function(dt)
    if clock<nextThink then return end;nextThink=clock+.2
    local actors,total={},0;for id,p in pairs(props)do total=total+1;if p.alive then actors[#actors+1]=id end end;table.sort(actors)
    for _,n in pairs(nodes)do if n.ready and not n.simulated then
        n.simulated=true;n.dirty=true
        if total<32 and #actors<(legacy and 3 or 6)and not initial(n.x,n.z,n.l)and hash(n.x,n.z,n.l*127+117)%3==0 then
            local player=nc.player.get_state();local gx,gz=n.x*8+n.px+.5,n.z*8+n.pz+.5;local at=localPoint({x=gx,y=n.base+.05,z=gz})
            if distance(at,player.feet or player.position)>9 and not occupied(math.floor(gx),n.base,math.floor(gz))and not occupied(math.floor(gx),n.base+1,math.floor(gz))then
                local kind=hash(n.x,n.z,n.l*137+119)%2==0 and "chair"or "stool";local id=nc.spawn("stoolchair."..kind,at.x,at.y,at.z)
                if id then total=total+1;props[id]={kind=kind,alive=true,state="Idle",untilTime=clock+3,threat=0,born=clock};actors[#actors+1]=id end
            end
        end
    end end
    if #actors==0 then return end;captureProps();local player=nc.player.get_state();local held=nc.workspace.get_state().held
    -- One near brain per 0.2 s, using the committed terrain occupancy cache.
    for _=1,math.min(1,#actors)do thinkCursor=thinkCursor%#actors+1;local id=actors[thinkCursor];local p=props[id];if p and p.snapshot then tickCreature(id,p,p.snapshot,player,held)end end
end
