return {on_start=function()
    if nc.session.get_state().restored then return end
    assert(nc.spawn('surface_sdk_v0.sample',0,0.75,-2))
end}
