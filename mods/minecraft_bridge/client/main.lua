local opened=false
local phase=""
local videoGeneration=0
assert(nc.input.register_action("runtime",{default_key="F8"}))
local function label(text,hold)
    nc.ui.label("status",text,"top_left",hold or 0,1)
end
assert(nc.events.on("action:runtime",function(e)
    if e.data.phase~="pressed"then return end
    if opened then nc.minecraft.close();opened=false;label("Minecraft bridge отключён",3)
    else
        local ok,why=nc.minecraft.open()
        if ok then opened=true;phase="";label("Ожидание профиля Minecraft с NoContent Bridge Client…")
        else label("Не удалось открыть bridge: "..tostring(why),6)end
    end
end))
return {
    on_start=function()if nc.settings.get("intro")then label("Minecraft Bridge · F8 — подключить / отключить профиль Minecraft",5)end end,
    on_update=function()
        if not opened then return end
        local state=nc.minecraft.get_state()
        if state.attached and state.generation~=videoGeneration then videoGeneration=state.generation;nc.minecraft.command("video",nc.settings.get("resolution"),tonumber(nc.settings.get("capture_fps")))end
        local next=state.phase..state.reason..(state.screen_id or "")
        if next~=phase then
            phase=next
            if state.attached then
                if string.find(state.screen_id or "","DisconnectedScreen",1,true)then label("Соединение отклонено · причина показана в окне Minecraft",5)
                else label(state.playing and "" or "Minecraft подключён · выберите сервер в Multiplayer",state.playing and 0 or 5)end
            elseif state.reason=="start_selected_profile"then label("Запусти выбранную сборку Minecraft в своём лаунчере · мост подключится автоматически")
            else label("Ожидание Minecraft runtime"..(state.reason~="" and " · "..state.reason or ""))end
        end
    end,
    on_unload=function()if opened then nc.minecraft.close()end end
}
