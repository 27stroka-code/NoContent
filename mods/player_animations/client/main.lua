local elapsed
local variations
local entry = .24
local cycle = .66
local repetitions = 4
local durationScale = 1.3
local liftWidth = .14
local returnWidth = .11
local sweepEnd = entry + repetitions * cycle
local duration = sweepEnd + .34
local function smooth(x)
    x = math.max(0, math.min(1, x))
    return x*x*x*(x*(6*x - 15) + 10)
end
local function accelerated(progress)
    progress = math.max(0, math.min(1, progress))
    return smooth(progress * progress)
end
local function handMotion()
    return {
        angle = 40 + 20 * math.random(),
        returnWidth = returnWidth + (math.random(2) == 1 and 0 or .02 * math.random()),
    }
end
local function liftAt(time, liftStart, returnStart, hand)
    -- Clear the body's sweep before it reaches the hand's side.
    if time < returnStart then
        return hand.angle * smooth((time - liftStart) / liftWidth)
    end
    return hand.angle * (1 - accelerated((time - returnStart) / hand.returnWidth))
end
local function turnPhase(time, turn)
    local edge = .12
    -- Ease into and out of the whole sequence without stopping between turns.
    if turn == 1 and time < edge then
        local x = time / edge
        time = edge * x^3 * (6 - 8*x + 3*x*x)
    elseif turn == repetitions and time > 1 - edge then
        local x = (1 - time) / edge
        time = 1 - edge * x^3 * (6 - 8*x + 3*x*x)
    end
    return time - .35 * math.sin(2 * math.pi * time) / (2 * math.pi)
end
local function pose(t)
    local blend = smooth(t / entry) * smooth((duration - t) / (duration - sweepEnd))
    local turns = math.max(0, math.min(t, sweepEnd) - entry) / cycle
    local time = turns % 1
    local turn = math.min(repetitions, math.floor(turns) + 1)
    local phase = turnPhase(time, turn)
    local variation = variations[turn]
    local yaw = (phase * 360 + 180) % 360 - 180
    -- Hold the high pose through both hand passes, so the change in tilt is
    -- visible from the side instead of peaking while the torso faces away.
    local height = smooth((time - .10) / .17) * smooth((.90 - time) / .17)
    local pitch = math.max(34, math.min(56, 34 + 22 * height + variation.body * 4 * height * (1 - height)))
    local leftLift = liftAt(time, .04, .39, variation.left)
    local rightLift = liftAt(time, .51, .85, variation.right)
    return {
        experimental_version = 0,
        weight = blend,
        floor_contact = 1,
        arm_root_weight = 0,
        head_follows_torso = 1,
        support_bias = leftLift / variation.left.angle - rightLift / variation.right.angle,
        root = {x = pitch, y = yaw},
        left_arm = {z = -leftLift},
        right_arm = {z = rightLift},
    }
end
assert(nc.input.register_action("baby_swipes", {default_key="G",consume=true}))
assert(nc.events.on("action:baby_swipes", function(e)
    if e.data.phase ~= "pressed" or elapsed then return end
    variations = {}
    for turn = 1, repetitions do
        variations[turn] = {body = 20 * math.random() - 10, left = handMotion(), right = handMotion()}
    end
    local ok, err = nc.avatar.set_pose(pose(0))
    if ok then elapsed=0 else nc.ui.notify("Animation: "..tostring(err)) end
end))
return {on_update=function(dt)
    if not elapsed then return end
    elapsed=elapsed+dt/durationScale
    if elapsed>=duration then nc.avatar.clear_pose(); elapsed=nil; return end
    if not nc.avatar.set_pose(pose(elapsed)) then nc.avatar.clear_pose(); elapsed=nil end
end}
