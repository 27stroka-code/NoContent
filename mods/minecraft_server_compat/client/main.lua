local generation,wasPlaying=0,false
local dimension,lastHealth="",20
local lastReason=""
local function negotiate()
    local state=nc.minecraft.get_state()
    if state.attached then nc.minecraft.command("companion","",1)end
end
assert(nc.input.register_action("negotiate",{default_key="F9"}))
assert(nc.events.on("action:negotiate",function(e)if e.data.phase=="pressed"then negotiate()end end))
return {
    on_update=function()
        local state=nc.minecraft.get_state()
        if state.playing and (not wasPlaying or generation~=state.generation or dimension~=state.dimension or lastHealth<=0 and state.health>0)then
            generation=state.generation;negotiate()
            nc.ui.label("mode","Minecraft · V — режим ULTRAKILL · в одиночной игре доступен владельцу мира","bottom_left",5,1)
        end
        wasPlaying=state.playing;dimension=state.dimension;lastHealth=state.health
        if state.ultrakill then nc.ui.label("mode","","bottom_left",0,0)end
        if state.ability_reason~=lastReason then
            lastReason=state.ability_reason
            if lastReason~="" and lastReason~="permission_required" then nc.ui.notify("Сервер выключил способности ULTRAKILL: "..lastReason)end
        end
    end,
    on_unload=function()nc.minecraft.command("companion","",0)end
}
