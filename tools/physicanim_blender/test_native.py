"""Verify an exported Blender reaction in the real OpenGL or Vulkan game."""
import argparse
import json
import os
import shutil
import subprocess
import tempfile
import time
from pathlib import Path
from zipfile import ZipFile


ROOT = Path(__file__).resolve().parents[2]
PRELUDE = """
local host=nc
local actions,restored={},@RESTORED@
local peakMorph,peakBone,cleared=0,0,{}
local terms=@TERMS@
local tested={}
local function verifyPose(kind,value)
    if tested[kind] then return end
    local event
    for _,candidate in ipairs(host.physics.results(0)) do
        if candidate.kind=="impact" and candidate.other_material==@MATERIAL@ then event=candidate end
    end
    assert(event,"visual response has no matching physical impact")
    local sum=0
    for _,term in ipairs(terms) do
        if term.kind==kind then
            local x=event.values[term.field]
            if term.field=="angle" then
                local n=event.normal
                local length=math.sqrt(n.x*n.x+n.y*n.y+n.z*n.z)
                x=math.deg(math.acos(math.min(1,math.abs(n.y/length))))
            end
            assert(type(x)=="number","missing physical input "..term.field)
            local keys=term.keys
            local low,high=keys[1],keys[2]
            for i=2,#keys do
                low,high=keys[i-1],keys[i]
                if x<=high[1] then break end
            end
            local fraction=math.max(0,math.min(1,(x-low[1])/(high[1]-low[1])))
            sum=sum+low[2]+fraction*(high[2]-low[2])
            tested.count=(tested.count or 0)+1
        end
    end
    local actual=kind=="morph" and value[1] or value[3]
    assert(math.abs(actual-sum)<.0001,string.format("%s: expected %.5f, got %.5f",kind,sum,actual))
    tested[kind]=true
end
local nc=setmetatable({
    events=setmetatable({on=function(name,fn)
        actions[name]=fn
        return host.events.on(name,fn)
    end},{__index=host.events}),
    physics_visual=setmetatable({model_pose=function(id,kind,name,value)
        local applied,reason
        if value then applied,reason=host.physics_visual.model_pose(id,kind,name,value)
        else applied,reason=host.physics_visual.model_pose(id,kind,name) end
        assert(applied,reason)
        if value then
            verifyPose(kind,value)
            if kind=="morph" then peakMorph=math.max(value[1],peakMorph) end
            if kind=="bone" then peakBone=math.max(math.abs(value[3]),peakBone) end
            if not cleared.checked then
                local body=assert(host.physics.get_body(id))
                local p=body.position
                for _,hit in ipairs(assert(host.physics.query{kind="ray",
                    origin={p.x,p.y,p.z+.9},direction={0,0,-1},distance=1.8})) do
                    assert(hit.entity~=id,"GLB unexpectedly has a collider")
                end
                local ok,error=host.physics_visual.model_pose(id,"morph","missingTarget",{.5,0,0})
                assert(not ok and error=="model_morph_not_found")
                local snapshot=host.physics.get_snapshot()
                for _,row in ipairs(snapshot.bodies) do
                    if row.prefab:match("%.target$") then
                        assert(row.position.y>.949 and row.position.y<.951 and row.velocity.z==0)
                    end
                end
                cleared.checked=true
            end
        else cleared[kind]=true end
        return applied,reason
    end},{__index=host.physics_visual})
},{__index=host})
local function loadDemo()
"""
CHECK = """
end
local mod=loadDemo()
local elapsed,fired,done=0,false,false
local captured,resumed=false,false
return {
    on_start=mod.on_start,
    on_save=mod.on_save,
    on_update=function(dt)
        elapsed=elapsed+dt
        if not restored and not fired and elapsed>.12 and host.files.read("fire.txt") then
            fired=true
            elapsed=0
            actions["action:launch"]({data={phase="pressed"}})
        end
        if not captured and peakMorph>.5 and peakBone>20 then
            assert(host.files.write("peak.txt",string.format("%.3f %.3f",peakMorph,peakBone)))
            captured=true
        end
        if captured and @CAPTURE@ and not resumed then
            if not host.files.read("release.txt") then return end
            resumed=true
            elapsed=0
        end
        mod.on_update(dt)
        if done or elapsed<1.6 or (not restored and not fired) then return end
        if fired then
            assert(tested.count==#terms and peakMorph>.5 and peakBone>20 and cleared.morph and cleared.bone,
                string.format("reaction_missing_or_not_cleared: %.3f %.3f",peakMorph,peakBone))
        else assert(peakMorph==0 and peakBone==0,"old impact replayed") end
        assert(host.files.write("pass.txt",string.format("%d metrics, morph %.3f, bone %.3f",tested.count or 0,peakMorph,peakBone)))
        done=true
    end,
}
"""


def main(args):
    build = ROOT.parent / "NoContent-build/doriax085" / args.backend / "Release"
    qa = Path(tempfile.mkdtemp(prefix=f"physicanim-blender-{args.backend}-"))
    print(qa, flush=True)
    runtime = qa / "userdata"
    session = runtime / "sessions/bench"
    session.mkdir(parents=True)
    with ZipFile(args.mod) as archive:
        manifest_path = next(name for name in archive.namelist() if name.endswith("/manifest.json"))
        manifest = json.loads(archive.read(manifest_path))
        mod_id = manifest["id"]
        recipe = json.loads(archive.read(f"{mod_id}/recipes/reaction.json"))
        catalog = json.loads((Path(__file__).parent/"physicanim/metrics.json").read_text(encoding="utf-8"))
        fields = {metric["id"]: metric.get("field", "angle") for metric in catalog["metrics"]}
        if recipe["version"]==3:
            import mapping_native_hooks
            prelude,check=mapping_native_hooks.PRELUDE,mapping_native_hooks.CHECK
            terms=""
        elif recipe["version"]==2:
            import space_native_hooks
            prelude,check=space_native_hooks.PRELUDE,space_native_hooks.CHECK
            terms=""
        else:
            prelude,check=PRELUDE,CHECK
            terms = ",".join('{kind=%s,field=%s,keys={%s}}' % (
                json.dumps(curve["target"]["kind"]), json.dumps(fields[curve["metric"]]),
                ",".join("{" + ",".join(map(str, key)) + "}" for key in curve["keys"]))
                for curve in recipe["curves"])
        mod = qa / "mods" / mod_id
        for name in ("manifest.json", "server/prefabs.json", "client/main.lua", "models/reaction.glb"):
            path = mod / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(archive.read(f"{mod_id}/{name}"))
    selected=[mod_id]
    consumer=None
    if recipe["version"]>=2:
        consumer="physicanim_qa_consumer"
        selected.append(consumer)
        path=qa/"mods"/consumer
        (path/"client").mkdir(parents=True)
        (path/"manifest.json").write_text(json.dumps({
            "id":consumer,"name":"PhysicAnim provider bridge QA","version":"0.1.0",
            "apiVersion":1,"dependencies":[mod_id],"clientEntry":"client/main.lua",
            "capabilities":["physics_models","session_files"],
        }),encoding="utf-8")
        (mod/"physics-metrics.json").write_text(json.dumps({
            "version":1,"events":[{"id":"impact","label":"Contact","mode":"event"}],
            "metrics":[{"id":mod_id+":points","label":"Contact points","type":"scalar","group":"Contact",
                        "unit":"count","min":0,"max":8,"field":"contact_points","events":["impact"]}],
        }),encoding="utf-8")
        (path/"client/main.lua").write_text(f"""
local checked=false
return {{
    on_start=function()
        local events,why=nc.physics.results(0,"undeclared_provider")
        assert(not events and why=="physics_provider_not_shared",tostring(why))
    end,
    on_update=function()
        if checked then return end
        for _,event in ipairs(assert(nc.physics.results(0,{json.dumps(mod_id)}))) do
            if event.kind=="impact" then
                assert(event.values.contact_points>0)
                assert(nc.files.write("provider-pass.txt","declared provider returned measured contact data"))
                checked=true
                return
            end
        end
    end,
}}
""",encoding="utf-8")
    lua_path = mod / "client/main.lua"
    script = lua_path.read_text(encoding="utf-8")
    (session / "session.json").write_text(json.dumps({
        "version":1,"id":"bench","name":"PhysicAnim Blender QA","world_type":"standard",
        "mods":selected,"room":{"x":16,"y":5,"z":16,"ceiling":True,"sun_preset":1},
        "autosave_minutes":5,"updated":"2026-12-04 00:00","has_snapshot":False,
        "player":{"position":[0,.95,4],"yaw":0,"pitch":0,"crouched":False},"entities":[],
    }), encoding="utf-8")
    (runtime / "settings.json").write_text(json.dumps({
        "version":1,"backend":args.backend,"width":960,"height":540,"fullscreen":False,"volume":0,
        "sensitivity":1,"language":"en","vsync":False,"taa":False,"world_gi":0,
    }), encoding="utf-8")
    for folder in ("assets", "lua"):
        subprocess.run(["cmd", "/c", "mklink", "/J", str(qa/folder), str(build/folder)],
                       check=True, capture_output=True)
    shutil.copyfile(build/"NoContent.exe", qa/"NoContent.exe")
    (qa/"nocontent.portable").touch()
    session_files = session/mod_id
    session_files.mkdir()
    for restored in (False, True):
        helper = (prelude.replace("@RESTORED@", str(restored).lower())
                  .replace("@TERMS@", "{"+terms+"}")
                  .replace("@MATERIAL@", json.dumps(mod_id+":cardboard")))
        lua_path.write_text(helper+script+check.replace("@CAPTURE@", str(bool(args.capture)).lower()), encoding="utf-8")
        for name in ("pass.txt", "peak.txt", "fire.txt", "release.txt"):
            (session_files/name).unlink(missing_ok=True)
        stop = qa/"native-qa-exit.request"
        stop.unlink(missing_ok=True)
        status = subprocess.STARTUPINFO()
        status.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        status.wShowWindow = 1 if args.capture and not restored else 0
        process = subprocess.Popen([str(qa/"NoContent.exe"), "--session", "bench"], cwd=qa, startupinfo=status,
                                   env=dict(os.environ, NC_USERDATA=str(runtime),
                                            NC_NATIVE_SESSION_QA="1", NC_DIAGNOSTICS_QUIET="1"))

        def wait_file(path, timeout=14):
            deadline = time.monotonic()+timeout
            while time.monotonic()<deadline and process.poll() is None:
                errors = runtime/"logs/mod-diagnostics.jsonl"
                if errors.exists() and '"disabled":true' in errors.read_text(encoding="utf-8"):
                    raise RuntimeError(errors.read_text(encoding="utf-8"))
                if path.exists() and path.stat().st_size:
                    return
                time.sleep(.04)
            log = runtime/"logs/nocontent.log"
            raise RuntimeError(f"Missing {path.name}, game status {process.poll()}\n"
                               + (log.read_text(encoding="utf-8",errors="replace")[-2300:] if log.exists() else ""))

        def capture(name):
            path = qa/"room-preview.png"
            for _ in range(3):
                path.unlink(missing_ok=True)
                (qa/"native-qa-capture.request").touch()
                wait_file(path, 8)
                time.sleep(.10)
                data = path.read_bytes()
                # The checked room is textured and never compresses like an empty Win32 surface.
                if len(data) > 64*1024 and data.endswith(b"IEND\xaeB\x60\x82"):
                    (args.capture/f"{args.backend}-{name}.png").write_bytes(data)
                    return
                time.sleep(.25)
            raise RuntimeError(f"No rendered framebuffer for {name}")

        try:
            if not restored:
                if args.capture:
                    wait_file(session_files/"targets.txt")
                    time.sleep(.35)
                    capture("before")
                (session_files/"fire.txt").write_text("go")
                if args.capture:
                    wait_file(session_files/"peak.txt")
                    capture("impact")
                    (session_files/"release.txt").write_text("go")
            wait_file(session_files/"pass.txt")
            if consumer and not restored:
                wait_file(session/consumer/"provider-pass.txt")
            if recipe["version"]==3 and not restored:
                report=mapping_native_hooks.verify(recipe,session_files/"pass.txt")
                log=(runtime/"logs/nocontent.log").read_text(encoding="utf-8",errors="replace")
                assert "[WORLD_MODEL] looping=" in log,"ordinary GLB clip was not started"
                if args.report:
                    shutil.copyfile(session_files/"pass.txt",args.report)
            else:
                report=(session_files/"pass.txt").read_text()
            print(f"{args.backend} {'reopened' if restored else 'real impact'}: {report}",flush=True)
            stop.touch()
            assert process.wait(timeout=8)==0
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("backend", choices=("gl", "vk"))
    cli.add_argument("mod", type=Path)
    cli.add_argument("--capture", type=Path)
    cli.add_argument("--report", type=Path)
    args = cli.parse_args()
    if args.capture:
        args.capture.mkdir(parents=True, exist_ok=True)
    main(args)
