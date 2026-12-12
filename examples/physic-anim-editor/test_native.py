from pathlib import Path
import argparse
import json
import os
import shutil
import subprocess
import tempfile
import time

from build import demo_files


ROOT = Path(__file__).resolve().parents[2]
PREFIX = """local host = nc
local actions, peaks, verified = {}, {0, 0}, {}
local nc = setmetatable({
    events = setmetatable({on = function(name, fn)
        actions[name] = fn
        return host.events.on(name, fn)
    end}, {__index = host.events}),
    set_position = function(id, x, y, z)
        local side = x < 0 and 1 or 2
        peaks[side] = math.max(peaks[side], y-1.66)
        local ok, why = host.set_position(id, x, y, z)
        if y > 1.68 and not verified[id] then
            local hits=assert(host.physics.query{kind="ray",origin={x,y,z+1},direction={0,0,-1},distance=2})
            for _,hit in ipairs(hits) do assert(hit.entity~=id,"visual_target_has_collider") end
            verified[id]=true
        end
        return ok, why
    end,
},{__index = host})
local function loadDemo()
"""
SUFFIX = r"""
end
local mod=loadDemo()
local elapsed,fired,done=0,false,false
local restored=@RESTORED@
local last,observed=0,{}
return {
    on_start=mod.on_start,
    on_update=function(dt)
        mod.on_update(dt)
        if done then return end
        elapsed=elapsed+dt
        if not restored and not fired and elapsed>.15 then
            actions["action:launch"]({data={phase="pressed"}})
            fired=true
        end
        for _,e in ipairs(host.physics.results(last)) do
            if e.sequence>last then
                last=e.sequence
                if #observed<16 then
                    observed[#observed+1]=string.format("%s/%s/%s/%s",e.kind,e.material,e.other_material,e.values.normal_impulse)
                end
            end
        end
        if elapsed<1.6 then return end
        if restored then assert(peaks[1]==0 and peaks[2]==0,"old_impact_played_after_reload")
        else
            local snap=host.physics.get_snapshot()
            local positions={}
            for _,b in ipairs(snap.bodies) do positions[#positions+1]=string.format("%d: %.2f/%.2f v%.2f",b.entity,b.position.y,b.position.z,b.velocity.z) end
            assert((@EXPORTED@ and peaks[1]>.04 or not @EXPORTED@ and peaks[1]>.22 and peaks[1]>2*peaks[2]) and peaks[2]>.07,
                string.format("missing_material_curves: %.3f / %.3f [%s] [%d %s]",
                    peaks[1],peaks[2],table.concat(observed,", "),snap.tick,table.concat(positions,", ")))
        end
        assert(nc.files.write("physicanim.pass",string.format("%.3f %.3f",peaks[1],peaks[2])))
        done=true
    end,
    on_save=mod.on_save,
}
"""


def main():
    parser = argparse.ArgumentParser(description="Run the shipped demo using the real Jolt and Lua runtime.")
    parser.add_argument("backend", choices=("gl", "vk"))
    parser.add_argument("--recipe", type=Path, help="Override the cardboard recipe with a JSON exported from the editor.")
    args = parser.parse_args()
    backend = args.backend
    build = ROOT.parent / "NoContent-build/doriax085" / backend / "Release"
    qa = Path(tempfile.mkdtemp(prefix=f"physic-anim-{backend}-"))
    userdata = qa / "userdata"
    session = userdata / "sessions/physicanim"
    session.mkdir(parents=True)
    (session / "session.json").write_text(json.dumps({
        "version": 1, "id": "physicanim", "name": "PhysicAnim QA",
        "world_type": "standard", "mods": ["physicanim_demo"], "mod_options": {},
        "room": {"x": 16, "y": 5, "z": 16, "ceiling": True, "sun_preset": 1},
        "autosave_minutes": 5, "updated": "2026-12-04 00:00", "has_snapshot": False,
        "player": {"position": [0, 0.95, 4], "yaw": 0, "pitch": 0, "crouched": False}, "entities": [],
    }), encoding="utf-8")
    (userdata / "settings.json").write_text(json.dumps({
        "version": 1, "backend": backend, "width": 640, "height": 480,
        "fullscreen": False, "volume": 0, "sensitivity": 1, "language": "en",
        "vsync": False, "taa": False, "world_gi": 0,
    }), encoding="utf-8")
    for folder in ("assets", "lua"):
        subprocess.run(["cmd", "/c", "mklink", "/J", str(qa / folder), str(build / folder)],
                       check=True, capture_output=True)
    shutil.copyfile(build / "NoContent.exe", qa / "NoContent.exe")
    (qa / "nocontent.portable").touch()
    files = demo_files()
    folder = qa / "mods/physicanim_demo"
    for name, data in files.items():
        file = folder / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(data)
    validator = build.parents[1] / "gl/Release/NoContentValidateMods.exe"
    check = subprocess.run([str(validator), str(qa / "mods")],
                           capture_output=True, text=True)
    if check.returncode:
        raise RuntimeError(check.stdout + check.stderr)
    marker = session / "physicanim_demo/physicanim.pass"
    if args.recipe:
        marker.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(args.recipe, marker.with_name("effect.json"))
    stop = qa / "native-qa-exit.request"
    print(qa, flush=True)
    for restored in (False, True):
        source = files["client/main.lua"].decode("utf-8")
        suffix = SUFFIX.replace("@RESTORED@", str(restored).lower()).replace("@EXPORTED@", str(bool(args.recipe)).lower())
        (folder / "client/main.lua").write_text(PREFIX + source + suffix, encoding="utf-8")
        marker.unlink(missing_ok=True)
        stop.unlink(missing_ok=True)
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        game = subprocess.Popen([str(qa / "NoContent.exe"), "--session", "physicanim"], cwd=qa,
                                startupinfo=startup, env=dict(os.environ, NC_NATIVE_SESSION_QA="1",
                                                              NC_DIAGNOSTICS_QUIET="1", NC_USERDATA=str(userdata)))
        try:
            deadline = time.monotonic() + 16
            mod_log = userdata / "logs/mod-diagnostics.jsonl"
            while time.monotonic() < deadline and game.poll() is None and not marker.exists():
                if mod_log.exists() and '"disabled":true' in mod_log.read_text(encoding="utf-8"):
                    break
                time.sleep(.05)
            if not marker.exists():
                logs = list((userdata / "logs").glob("*.log"))
                logs += list((userdata / "logs").glob("mod-diagnostics.jsonl"))
                raise RuntimeError(f"NoContent status {game.poll()}\n" + "\n".join(
                    f"{p.name}: {p.read_text(encoding='utf-8',errors='replace')[-1600:]}" for p in logs))
            print(f"{backend} {'restore' if restored else 'real impacts'} {marker.read_text()}", flush=True)
            stop.touch()
            assert game.wait(timeout=8) == 0
        finally:
            if game.poll() is None:
                game.kill()
                game.wait()


if __name__ == "__main__":
    main()
