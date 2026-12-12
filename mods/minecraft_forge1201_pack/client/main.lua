assert(nc.input.register_action("status",{default_key="F7"}))
local function status()
    local s=nc.minecraft.get_state()
    local message
    if not s.attached then
        message="Forge-сборка · запусти выбранный профиль Minecraft в своём лаунчере, затем F8"
    elseif s.runtime_loader~="forge" or s.runtime_minecraft~="1.20.1" then
        message="Подключён другой профиль: "..tostring(s.runtime_minecraft).." / "..tostring(s.runtime_loader).." "..tostring(s.runtime_version)
    else
        message="Minecraft "..s.runtime_minecraft.." · Forge "..s.runtime_version
        message=message..(s.companion and " · серверный адаптер подключён" or " · серверный адаптер пока не подключён")
        if s.ability_reason~="" then message=message.." · "..s.ability_reason end
    end
    nc.ui.label("forge_status",message,"top_left",7,1)
end
assert(nc.events.on("action:status",function(e)if e.data.phase=="pressed"then status()end end))
local lastReason=""
return {
    on_start=function()if nc.settings.get("intro")then status()end end,
    on_update=function()
        local s=nc.minecraft.get_state()
        local reason=s.ability_reason or ""
        if reason~=lastReason then
            lastReason=reason
            if reason=="external_movement_owner"then
                nc.ui.label("forge_status","Движением управляет Ultracraft. Выключи его режим крыльев, затем нажми V для режима NoContent.","top_left",8,1)
            end
        end
    end
}
