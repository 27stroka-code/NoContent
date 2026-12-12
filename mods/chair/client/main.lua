local prefab = "chair.wooden_chair"
local chairIds = {}
local seated
local actionEnabled = false
local sitDuration, seatedEye, seatForward = .72, 1.162, .09
local radians = math.pi / 180

local function ease(t)
    t = math.max(0, math.min(1, t))
    return t*t*t*(t*(6*t - 15) + 10)
end

local function yawOf(direction)
    return math.atan(direction.x, direction.z) / radians
end

local function chairYaw(chair)
    local q = chair.rotation
    return math.atan(2*(q.w*q.y + q.x*q.z), 1-2*(q.x*q.x + q.y*q.y)) / radians
end

local function support(x, y, z)
    local hit = nc.world.raycast_from(x, y + .55, z, 0, -1, 0, 1.10)
    if not hit or not hit.hit or hit.normal.y < .94 then return nil end
    if hit.entity then
        local body = nc.get_entity(hit.entity)
        if not body or body.motion ~= "static" or body.prefabId == prefab then return nil end
    end
    return hit.position.y
end

local function spawnChair()
    local p = nc.player.get_state()
    local yaw = yawOf(p.direction)
    local sx, cz = math.sin(yaw * radians), math.cos(yaw * radians)
    local x, z = p.feet.x + 1.7*sx, p.feet.z + 1.7*cz
    local y = support(x, p.feet.y, z)
    if y then
        for _, dx in ipairs({-.21,.21}) do
            for _, dz in ipairs({-.21,.21}) do
                local corner = support(x+dx*cz+dz*sx, y, z-dx*sx+dz*cz)
                if not corner or math.abs(corner-y) > .035 then y = nil; break end
            end
            if not y then break end
        end
    end
    local clearance = y and nc.world.spherecast_from(x,y+.39,z,0,1,0,1.25,.36)
    if not clearance or clearance.hit then
        nc.ui.notify("Перед игроком нужно свободное ровное место.")
        return
    end
    local id = nc.spawn(prefab,x,y+.002,z)
    if not id then nc.ui.notify("Не удалось поставить стул."); return end
    local halfYaw = (yaw + 180) * radians * .5
    if not nc.set_rotation(id,math.cos(halfYaw),0,math.sin(halfYaw),0) then
        nc.remove(id)
        return
    end
    nc.ui.notify("Стул поставлен. Подойди к нему и нажми G.")
end

local function findChair(p)
    if p.cursor then return nil end
    local nearest, best = nil, 1.8^2
    for id in pairs(chairIds) do
        local chair = nc.get_entity(id)
        if chair then
            local c = chair.position
            local dx, dz = p.feet.x-c.x, p.feet.z-c.z
            local distance = dx*dx + dz*dz
            if distance < best and math.abs(p.feet.y-c.y) <= .60 then
                nearest, best = chair, distance
            end
        end
    end
    return nearest
end

local function canSit(p, chair)
    if not p.grounded or p.crouched then
        return false, "Встань на ноги рядом со стулом."
    end
    local c = chair.position
    local dx, dz = p.feet.x-c.x, p.feet.z-c.z
    local yaw = chairYaw(chair)*radians
    local front = dx*math.sin(yaw) + dz*math.cos(yaw)
    if front < .20 then return false, "Подойди к стулу со стороны сиденья." end
    local dy = c.y+.62-p.eye.y
    local length = math.sqrt(dx*dx+dy*dy+dz*dz)
    local ray = nc.world.raycast_from(p.eye.x,p.eye.y,p.eye.z,-dx/length,dy/length,-dz/length,length)
    if not ray or (ray.hit and ray.entity ~= chair.id) then
        return false, "Подойди к стулу ближе: проход перекрыт."
    end
    return true
end

-- Alternating extrema with matched acceleration at each reversal.
local firstLean = .86
local peaks = {6.2, -5.6, 6.7, -6.1, 5.7, -6.4, 6.4, -5.8}
local intervals = {1.17, 1.28, 1.12, 1.35, 1.24, 1.16, 1.31, 1.20}
local cycleLength = 0
for _, interval in ipairs(intervals) do cycleLength = cycleLength + interval end

local function leanSegment(a, b, duration, t)
    local u = t/duration
    local v = 1-u
    -- Quintic Hermite interpolation: zero speed and acceleration proportional to
    -- the signed displacement at each endpoint, independent of segment length.
    local curvature = -2.5 * duration^2 * (a*u*u*v^3 + b*u^3*v*v)
    return a + (b-a)*ease(u) + curvature
end

local function leanAt(time)
    if time <= 0 then return 0 end
    if time < firstLean then return leanSegment(0,peaks[1],firstLean,time) end
    local t = (time-firstLean) % cycleLength
    for i, interval in ipairs(intervals) do
        if t < interval then return leanSegment(peaks[i],peaks[i % #peaks + 1],interval,t) end
        t = t-interval
    end
    return peaks[1]
end

local function spring(position, velocity, target, rate, dt)
    -- Exact critically damped update for a target held over this short step.
    local offset = position-target
    local drift = velocity+rate*offset
    local decay = math.exp(-rate*dt)
    return target+(offset+drift*dt)*decay,(velocity-rate*drift*dt)*decay
end

local function advanceHead(s, time)
    while s.headTime < time do
        local dt = math.min(time-s.headTime,1/120)
        local target = .82*leanAt(s.headTime+dt*.5)
        s.head,s.headSpeed = spring(s.head,s.headSpeed,target,6.5,dt)
        s.headTime = s.headTime+dt
    end
end

local function bodyPose(time)
    local roll = leanAt(time)
    local shoulder = leanAt(time-.13)
    local balance = leanAt(time-.23)
    local breath = ease(time/.8)*math.sin(time*1.67)
    return {x=.085*balance+.27*breath,y=-.11*shoulder,z=roll},
           {x=-.00165*balance,z=-.0015*breath}, balance
end

-- Match the rigid torso and arm pyramids used by the avatar renderer.
local armLength = (.70-.12*math.sin(24*radians))/math.cos(24*radians)
local armHalfWidth, armHalfDepth = .12, .28/3
local seatHalfWidth = .245
local armStep = 1/120

local function armSupport(time)
    local torso, offset = bodyPose(time)
    local x, y, z = torso.x*radians, torso.y*radians, torso.z*radians
    local sx,cx,sy,cy,sz,cz = math.sin(x),math.cos(x),math.sin(y),math.cos(y),math.sin(z),math.cos(z)
    -- Rows of Rz * Ry * Rx, in the planes used for clearance.
    local xx,xy,xz = cz*cy,cz*sy*sx-sz*cx,cz*sy*cx+sz*sx
    local yx,yy,yz = sz*cy,sz*sy*sx+cz*cx,sz*sy*cx-cz*sx
    local rounding = .0006
    local widthDrop, depthDrop = .18*yx, .14*yz
    local baseDrop = math.sqrt(widthDrop^2+rounding^2)+math.sqrt(depthDrop^2+rounding^2)
    return {
        x=offset.x+.54*xy, z=offset.z+.54*cy*sx,
        height=seatedEye-.15-.47+.54*(yy-1)+baseDrop,
        xx=xx,xy=xy,xz=xz,yx=yx,yy=yy,yz=yz,
    }
end

local function armLimit(support, side, pitch)
    -- Keep the inner edge of the arm beyond the side of the seat wherever
    -- it drops below the seat plane. Also separate it from the torso cone.
    local inner = math.atan(armHalfWidth,armLength*math.cos(pitch)-armHalfDepth*math.abs(math.sin(pitch)))
    local seat = math.atan(seatHalfWidth+.008-side*support.x,support.height)
    local torso = 0
    for _, x in ipairs({-.18,.18}) do
        for _, z in ipairs({-.14,.14}) do
            local sideX = side*(support.xx*x-.54*support.xy+support.xz*z)
            local down = .54*support.yy-support.yx*x-support.yz*z
            torso = math.max(torso,math.atan(sideX,down))
        end
    end
    return math.max(seat,torso)+inner+.75*radians
end

local function advanceArms(s, duration)
    while s.armTime < duration do
        local dt = math.min(duration-s.armTime,armStep)
        local time = s.armTime+dt-1
        local center = armSupport(time)
        local before, after = armSupport(time-armStep),armSupport(time+armStep)
        local ax = (before.x-2*center.x+after.x)/armStep^2
        local az = (before.z-2*center.z+after.z)/armStep^2
        for index, arm in ipairs(s.arms) do
            local side = index==1 and -1 or 1
            local pitchAcceleration = (-9.81*math.sin(arm.pitch)+az*math.cos(arm.pitch))/.54
            arm.pitchSpeed = (arm.pitchSpeed+pitchAcceleration*dt)*math.exp(-5.8*dt)
            arm.pitch = arm.pitch+arm.pitchSpeed*dt
            local fall = (-9.81*math.sin(arm.angle)-side*ax*math.cos(arm.angle))/.54
            arm.speed = (arm.speed+fall*dt)*math.exp(-5.4*dt)
            local limit = armLimit(center,side,arm.pitch)
            local nextAngle = arm.angle+arm.speed*dt
            if nextAngle < limit then
                arm.angle = limit
                arm.speed = math.max(0,arm.speed)
            else
                arm.angle = nextAngle
            end
        end
        s.armTime = s.armTime+dt
    end
end

local function seatedPose(entryBlend, yaw, s, time)
    local torso, offset, balance = bodyPose(time)
    local left, right
    if s.time >= sitDuration then
        left = {x=s.arms[1].pitch/radians,z=24-s.arms[1].angle/radians}
        right = {x=s.arms[2].pitch/radians,z=s.arms[2].angle/radians-24}
    else
        local splay = 6+14*entryBlend
        local reach = 8*entryBlend
        left, right = {x=reach,z=-splay},{x=reach,z=splay}
    end
    return {
        experimental_version=0,
        torso_base_pivot=1, body_yaw=yaw, head_pitch_weight=1-.70*entryBlend,
        local_offset=offset, torso=torso,
        head={x=-.052*balance,z=s.head},
        left_arm=left, right_arm=right,
    }
end

local function stand()
    if not nc.player.anchor(0) then
        nc.ui.notify("Рядом со стулом нет места, чтобы встать.")
        return
    end
    seated = nil
    nc.avatar.clear_pose()
end

local function sit(chair, p)
    local yaw = chairYaw(chair)
    local angle = yaw*radians
    local dx, dz = p.feet.x-chair.position.x, p.feet.z-chair.position.z
    local y = p.feet.y-chair.position.y
    local eye = math.max(.4,math.min(1.8,p.eye.y-p.feet.y))
    local fromYaw = yawOf(p.direction)
    local turn = (yaw - fromYaw + 180) % 360 - 180
    if not nc.avatar.set_pose({experimental_version=0,weight=0}) then
        nc.ui.notify("Дождись окончания текущей анимации.")
        return
    end
    local x = dx*math.cos(angle)-dz*math.sin(angle)
    local z = dx*math.sin(angle)+dz*math.cos(angle)
    if not nc.player.anchor(chair.id,x,y,z,eye,fromYaw) then
        nc.avatar.clear_pose()
        nc.ui.notify("Освободи управление персонажем, чтобы сесть.")
        return
    end
    seated = {id=chair.id,time=0,x=x,y=y,z=z,eye=eye,yaw=fromYaw,turn=turn,raised=y<-.12,head=0,headSpeed=0,headTime=0,
        armTime=0,arms={
            {angle=44*radians,pitch=8*radians,speed=0,pitchSpeed=0},
            {angle=44*radians,pitch=8*radians,speed=0,pitchSpeed=0},
        }}
end

assert(nc.workspace.tool({id="chair",title="Стул",icon="textures/chair.png"}))
assert(nc.input.register_action("sit",{default_key="G",consume=true,enabled=false}))
assert(nc.events.on("workspace:tool",function(e)
    if e.data.tool == "chair" and not seated then spawnChair() end
end))
assert(nc.events.on("entity:spawn",function(e)
    if e.data.prefab_id == prefab then chairIds[e.entity] = true end
end))
assert(nc.events.on("entity:removed",function(e)
    chairIds[e.removed_id] = nil
    if seated and seated.id == e.removed_id then
        seated = nil
        nc.avatar.clear_pose()
    end
end))
assert(nc.events.on("action:sit",function(e)
    if e.data.phase ~= "pressed" then return end
    if seated then stand(); return end
    local p = nc.player.get_state()
    local chair = findChair(p)
    if not chair then return end
    local allowed, reason = canSit(p,chair)
    if allowed then sit(chair,p) else nc.ui.notify(reason) end
end))

return {
    -- Preserve the existing stool provider for callers and saved sessions.
    spawn = function(x,y,z) return nc.spawn("chair.stool",x or 0,y or 0,z or 0) end,
    on_update = function(dt)
        if not seated then
            local enabled = next(chairIds) ~= nil and findChair(nc.player.get_state()) ~= nil
            if enabled ~= actionEnabled then
                nc.input.set_action_enabled("sit",enabled)
                actionEnabled = enabled
            end
            return
        end
        local s = seated
        local previous = s.time
        s.time = previous + dt
        local progress = s.time / sitDuration
        local blend = s.raised and ease((progress-.21)/.36) or ease(progress/.42)
        local yaw = s.yaw+s.turn*blend
        if previous < sitDuration then
            -- Turn and clear the seat with the arms before lowering onto it.
            local slide = s.raised and ease((progress-.39)/.49) or ease((progress-.25)/.61)
            local drop = s.raised and ease((progress-.58)/.42) or ease((progress-.46)/.54)
            local lift = s.raised and ease(progress/.38) or drop
            if not nc.player.anchor(s.id,s.x*(1-slide),s.y*(1-lift),
                s.z+(seatForward-s.z)*slide,s.eye+(seatedEye-s.eye)*drop,yaw) then
                stand()
                return
            end
        end
        local time = math.max(0,s.time-sitDuration-1)
        advanceHead(s,time)
        advanceArms(s,math.max(0,s.time-sitDuration))
        nc.avatar.set_pose(seatedPose(blend,yaw,s,time))
    end,
}
