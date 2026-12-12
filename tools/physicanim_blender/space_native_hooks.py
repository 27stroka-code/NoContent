PRELUDE = """
local host=nc
local actions,restored={},@RESTORED@
local poses,clearCount={},0
local nc=setmetatable({
    events=setmetatable({on=function(name,fn)
        actions[name]=fn
        return host.events.on(name,fn)
    end},{__index=host.events}),
    physics_visual=setmetatable({model_pose=function(id,kind,name,value)
        local ok,err
        if value then
            ok,err=host.physics_visual.model_pose(id,kind,name,value)
            if kind=="morph_offset" then poses[name]=math.max(value[1],poses[name] or 0) end
        else
            ok,err=host.physics_visual.model_pose(id,kind,name)
            clearCount=clearCount+1
        end
        assert(ok,err)
        return ok
    end},{__index=host.physics_visual})
},{__index=host})
local function loadDemo()
"""

CHECK = """
end
local mod=loadDemo()
local elapsed,case,last=0,0,0
local started,captured,done=false,false,false
local expected={1,2,3,1,1,1}
local records={}
local boundaryPose
local impact,damage
local target
return {
    on_start=function()
        mod.on_start()
        for _,b in ipairs(host.physics.get_snapshot().bodies) do
            if b.prefab:match("%.target$") then target=b.entity end
        end
        assert(target,"no bench wall")
        assert(host.files.write("targets.txt","ready"))
    end,
    on_update=function(dt)
        if done then return end
        if not started then
            if not restored and not host.files.read("fire.txt") then return end
            started=true
        end
        elapsed=elapsed+dt
        if restored then
            mod.on_update(dt)
            if elapsed>.3 then
                assert(next(poses)==nil,"restored pose replayed")
                assert(host.files.write("pass.txt","restored without replay"))
                done=true
            end
            return
        end
        if case==0 then
            case=1
            elapsed=0
            actions["action:launch"]({data={phase="pressed"}})
        end
        if captured and @CAPTURE@ and not host.files.read("release.txt") then elapsed=elapsed-dt;return end
        for _,event in ipairs(host.physics.results(last)) do
            last=math.max(last,event.sequence)
            if event.kind=="impact" and event.other==target and not impact then impact=event end
            if event.kind=="damage" and event.entity==target and impact and event.tick==impact.tick and event.other==impact.entity then
                damage=event.values
            end
        end
        mod.on_update(dt)
        if case==1 and not captured and (poses.Face or 0)>.5 then
            assert(host.files.write("peak.txt","face pose applied over clip"))
            captured=true
        end
        if elapsed<1.05 then return end
        assert(impact and damage,"missing authoritative impact or wall outcome in case "..case)
        local v=impact.values
        assert(v.box_feature==expected[case],
            string.format("feature %s, expected %d, case %d",v.box_feature,expected[case],case))
        assert(math.abs(damage.thickness-.3)<.001 and v.body_mass>100 and v.normal_speed>10)
        if case==1 then assert(v.manifold_area>.03 and (poses.Face or 0)>.50 and not ((poses.Corner or 0)>.01),
            string.format("face %.4f, pose %.3f",v.manifold_area,poses.Face or 0)) end
        if case==2 then assert((poses.Edge or 0)>.65 and (poses.Face or 0)<.01,"edge pose missing") end
        if case==3 then assert((poses.Corner or 0)>.65 and (poses.Face or 0)<.01,"corner pose missing") end
        if case==4 then assert((poses.Face or 0)>.55 and (poses.Edge or 0)>.12,"interior face sample missing") end
        if case==5 then
            boundaryPose=poses.Damage or 0
            assert(damage.max_damage>0 and boundaryPose>.55,
                string.format("damage %.4f, pose %.3f, mass %.1f",damage.max_damage,boundaryPose,v.body_mass))
        end
        if case==6 then
            assert(v.normal_speed>60 and damage.max_damage>0 and math.abs((poses.Damage or 0)-boundaryPose)<.02,
                string.format("expected boundary pose %.3f, got %.3f at %.1f m/s",boundaryPose,poses.Damage or 0,v.normal_speed))
        end
        assert(clearCount>0,"visual channels did not clear")
        records[#records+1]=string.format("%d/%d mass=%.1f speed=%.1f area=%.4f damage=%.4f poses=%.3f,%.3f,%.3f,%.3f",
            case,v.box_feature,v.body_mass,v.normal_speed,v.manifold_area,damage.max_damage,poses.Face or 0,poses.Edge or 0,poses.Corner or 0,poses.Damage or 0)
        if case==#expected then
            assert(host.files.write("pass.txt",table.concat(records," | ")))
            done=true
            return
        end
        case=case+1
        elapsed,impact,damage,poses,clearCount=0,nil,nil,{},0
        actions["action:launch"]({data={phase="pressed"}})
    end,
}
"""
