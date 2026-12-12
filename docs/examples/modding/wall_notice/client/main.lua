assert(nc.events.on("custom:event_demo.wall_hit", function(event)
    local hits = event.data.hits
    assert(nc.ui.label("wall_hits", "Wall hits: " .. hits, "bottom_left", 4, 1))
    print("WALL_NOTICE hits=" .. hits)
end))
return {}
