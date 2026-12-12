return {
    on_update=function(dt)
        generationBusy=false
        if active and worldTick then generationBusy=worldTick(dt)end
    end,
    on_fixed_update=function(dt)
        clock=clock+dt
        if active then if interactionTick then interactionTick(dt)end;if aiTick and not generationBusy then aiTick(dt)end end
    end,
    on_start=function()if loadWorld then loadWorld()end end,
    on_save=function()if active and saveWorld then saveWorld(true)end end,
    on_unload=function()end,
}