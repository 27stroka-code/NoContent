local physics = {balls = {}}
assert(nc.events.on("entity:spawn", function(event)
    if event.data.restored and event.data.prefab_id == "physics.bouncy_ball" then
        physics.balls[#physics.balls + 1] = {id = event.entity, age = 0}
    end
end))

function physics.apply_impulse(entity_id, x, y, z)
    return nc.apply_impulse(entity_id, x, y, z)
end

function physics.on_action(action)
    if action == "interact" then
        if #physics.balls >= 8 then
            local oldest = table.remove(physics.balls, 1)
            nc.remove(oldest.id)
        end
        local id, err = nc.spawn("physics.bouncy_ball", 0, 1.25, 0.65)
        if not id then
            print("Physics mod could not spawn a ball: " .. err)
            return
        end
        local ok, impulseError = physics.apply_impulse(id, 0.7, 3.8, -0.4)
        if not ok then
            nc.remove(id)
            print("Physics mod could not launch the ball: " .. impulseError)
            return
        end
        physics.balls[#physics.balls + 1] = {id = id, age = 0}
    elseif action == "use" and #physics.balls > 0 then
        physics.apply_impulse(physics.balls[#physics.balls].id, 0, 2.5, -1.0)
    end
end

function physics.on_update(dt)
    for index = #physics.balls, 1, -1 do
        local ball = physics.balls[index]
        ball.age = ball.age + dt
        local entity = nc.get_entity(ball.id)
        if not entity or ball.age > 30 then
            if entity then nc.remove(ball.id) end
            table.remove(physics.balls, index)
        else
            local pulse = 0.65 + 0.35 * math.sin(ball.age * 5)
            nc.set_color(ball.id, pulse, 0.3 + pulse * 0.4, 1)
        end
    end
end

return physics
