"""Use real Jolt signals and capture the values submitted to the animated GLB."""
import csv
import importlib.util
import math
from pathlib import Path


PRELUDE = """
local host=nc
local actions,restored={},@RESTORED@
local poses={}
local nc=setmetatable({
    events=setmetatable({on=function(name,fn)
        actions[name]=fn
        return host.events.on(name,fn)
    end},{__index=host.events}),
    physics_visual=setmetatable({model_pose=function(id,kind,name,value)
        local ok,err
        if value then ok,err=host.physics_visual.model_pose(id,kind,name,value)
        else ok,err=host.physics_visual.model_pose(id,kind,name) end
        assert(ok,err)
        if kind=="morph_offset" or kind=="bone" then poses[name]=value end
        return ok
    end},{__index=host.physics_visual})
},{__index=host})
local function loadDemo()
"""

CHECK = r"""
end
local mod=loadDemo()
local elapsed,case,last=0,0,0
local marks={.25,.48,.72,1.00}
local rows={"case,time,speed,feature,wall,shot,damage,Face,Edge,Corner,Damage,Panel"}
local stage=1
local done,impact,target=false,nil,nil
local function launch()
    case=case+1
    elapsed,stage,impact=0,1,nil
    actions["action:launch"]({data={phase="pressed"}})
end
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
        if restored then
            elapsed=elapsed+dt
            mod.on_update(dt)
            if elapsed>.35 then
                assert(next(poses)==nil,"historic impact was replayed")
                assert(host.files.write("pass.txt","restored without replay"))
                done=true
            end
            return
        end
        if case==0 then
            if not host.files.read("fire.txt") then return end
            launch()
        end
        elapsed=elapsed+dt
        mod.on_update(dt)
        for _,event in ipairs(host.physics.results(last)) do
            last=math.max(last,event.sequence)
            if event.kind=="impact" and event.other==target then impact=event end
        end
        if elapsed<marks[stage] then return end
        assert(impact,"missing authoritative impact")
        local wall=assert(host.physics.get_thermal(target)).temperature_k
        local projectile=assert(host.physics.get_thermal(impact.entity)).temperature_k
        local damage
        for _,item in ipairs(host.physics.get_instances()) do
            if item.entity==target and item.model=="core:damage_accumulation" then damage=item.state.max_damage end
        end
        assert(damage,"missing wall damage state")
        if stage==1 and case==1 then assert(host.files.write("peak.txt","first live pose")) end
        local v=impact.values
        rows[#rows+1]=string.format("%d,%.9g,%.9g,%d,%.12g,%.12g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g",
            case,elapsed,v.normal_speed,v.box_feature,wall,projectile,damage,
            poses.Face and poses.Face[1] or 0,poses.Edge and poses.Edge[1] or 0,
            poses.Corner and poses.Corner[1] or 0,poses.Damage and poses.Damage[1] or 0,
            assert(poses.Panel,"no bone overlay")[3])
        stage=stage+1
        if stage<=#marks then return end
        if case<6 then launch();return end
        assert(host.files.write("pass.txt",table.concat(rows,"\n")))
        done=true
    end,
}
"""


def verify(recipe,report):
    module_path=Path(__file__).parent/"physicanim/space_math.py"
    spec=importlib.util.spec_from_file_location("space_math",module_path)
    mapping=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mapping)
    rows=[{k:float(v) for k,v in row.items()} for row in csv.DictReader(report.read_text().splitlines())]
    assert len(rows)==24
    by_case={i:[r for r in rows if r["case"]==i] for i in range(1,7)}
    for i,feature in enumerate((1,2,3,1,1,1),1):
        samples=by_case[i]
        assert all(r["feature"]==feature for r in samples)
        assert samples[-1]["wall"]>samples[0]["wall"]+.05
        assert samples[-1]["shot"]<samples[0]["shot"]-.1
    for row in rows:
        measured={"speed":row["speed"],"contact_feature":int(row["feature"]),
                  "live_wall_damage":row["damage"],"live_wall_temperature":row["wall"],
                  "live_projectile_temperature":row["shot"]}
        pose,*_=mapping.evaluate(recipe,[measured[i["id"]] for i in recipe["inputs"]])
        for t,expected in zip(recipe["targets"],pose):
            assert math.isclose(row[t["name"]],expected,rel_tol=0,abs_tol=2e-6),(row,t,expected)
    for i,name in enumerate(("Face","Edge","Corner"),1):
        assert by_case[i][-1][name]>.005
        assert all(abs(by_case[i][-1][other])<1e-8 for other in ("Face","Edge","Corner") if other!=name)
    assert by_case[1][-1]["Face"]>by_case[1][0]["Face"]+.002
    assert by_case[6][-1]["Face"]>by_case[5][-1]["Face"]+.035
    assert math.isclose(by_case[5][-1]["Damage"],.45,abs_tol=2e-6)
    return (f"{len(rows)} Blender/Lua matches; first face {by_case[1][0]['Face']:.3f} to {by_case[1][-1]['Face']:.3f}; "
            f"55/70 m/s end face {by_case[5][-1]['Face']:.3f}/{by_case[6][-1]['Face']:.3f}; Damage .450")
