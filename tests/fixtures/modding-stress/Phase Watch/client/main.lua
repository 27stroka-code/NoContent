assert(nc.events.on("custom:phase_relay.phase",function(event)
    local data=event.data
    assert(nc.ui.label("phase",string.format("Phase %d · %d kg",data.count,data.mass),"bottom_left",3,0.4))
    print(string.format("WATCH count=%d id=%d",data.count,data.id))
end))
