"""Exercise larger entity sets in real NoContent sessions."""
from argparse import ArgumentParser
import json
import os
from pathlib import Path
import shutil
from statistics import median
import subprocess

from test_diagnostics_native import event_rows, game_log, save
from test_modding_native import package


def fixture(root, scene, count):
    base = root / "mods" / "entity_scale"
    (base / "client").mkdir(parents=True)
    prefab = "entity_scale.sample"
    part = lambda size, offset: {"size": size, "offset": offset}
    box = part([.45, .45, .45], [0, 0, 0])
    seat = [part([.42, .08, .42], [0, .04, 0]), part([.42, .33, .08], [0, .22, .17])]
    legs = [part([.07, .27, .07], [x, -.13, z]) for x in [-.15, .15] for z in [-.15, .15]]
    config = {"type": "dynamic", "restitution": 0}
    if scene == "cells":
        config = {"enabled": False}
        box = part([.4, .08, .4], [0, 0, 0])
    save(base / "manifest.json", {"id": "entity_scale", "version": "1.0.0", "apiVersion": 1,
                                 "capabilities": ["visual_only_prefabs"], "content": [prefab]})
    save(base / "server" / "prefabs.json", {prefab: {
        "label": "Scaling fixture", "parts": seat + legs if scene == "chairs" else [box],
        "physics": config, "cast_shadows": scene != "cells"}})
    controller = f"""
        local scene, count = "{scene}", {count}
        local ids, alive = {{}}, {{}}
        local elapsed, frames, contacts, phase = 0, 0, 0, 0
        local framesMeasured, durationMeasured = 0, 0
        local restoring = false
        if scene == "pile" then
            assert(nc.events.on("physics:contact_begin",function(e)
                if e.data.other_kind == "entity" then contacts = contacts + 1 end
            end))
        end
        return {{
            on_start = function() restoring = nc.session.get_state().restored end,
            on_update = function(dt)
                if restoring then return end
                elapsed = elapsed + dt
                frames = frames + 1
                if frames > 30 then
                    framesMeasured = framesMeasured + 1
                    durationMeasured = durationMeasured + dt
                    if framesMeasured == 90 then
                        print(string.format("SCALE frame_ms=%.3f", 1000*durationMeasured/framesMeasured))
                    end
                end
                if #ids < count then
                    for i = #ids, math.min(#ids + 24, count) - 1 do
                        local x, y, z
                        if scene == "pile" then
                            x, y, z = (i%6-2.5)*.51, 1+math.floor(i/36)*.55, -4+math.floor(i/6)%6*.51
                        else
                            x, y, z = (i%16-7.5)*.78, scene=="cells" and .05 or .36, -7+math.floor(i/16)*.76
                        end
                        ids[i+1] = assert(nc.spawn("{prefab}",x,y,z))
                        if scene == "cells" then
                            alive[i] = i==19 or i==36 or i==50 or i==51 or i==52
                            assert(nc.set_color(ids[i+1],0,alive[i] and 1 or .18,0))
                        end
                    end
                elseif scene == "cells" and frames%8==0 then
                    local nextAlive = {{}}
                    for i=0,count-1 do
                        local x,y,neighbors=i%16,math.floor(i/16),0
                        for dy=-1,1 do for dx=-1,1 do
                            if (dx~=0 or dy~=0) and x+dx>=0 and x+dx<16
                                and alive[(y+dy)*16+x+dx] then neighbors=neighbors+1 end
                        end end
                        local live=neighbors==3 or (neighbors==2 and alive[i]==true)
                        nextAlive[i]=live
                        if live~=alive[i] then assert(nc.set_color(ids[i+1],0,live and 1 or .18,0)) end
                    end
                    alive=nextAlive
                    phase=phase+1
                    if phase==4 then print("SCALE grid_advanced") end
                elseif scene == "chairs" and phase == 0 and elapsed > .7 then
                    local state = assert(nc.get_entity(ids[1]))
                    if state.sleeping then
                        assert(nc.apply_impulse(ids[1],0,8,0))
                        phase=1
                    end
                elseif scene == "chairs" and phase == 1 then
                    assert(not assert(nc.get_entity(ids[1])).sleeping)
                    print("SCALE chair_woke")
                    phase=2
                elseif scene == "pile" and phase == 0 and contacts>=count then
                    print("SCALE pile_contacts")
                    phase=1
                end
            end
        }}
    """
    (base / "client" / "main.lua").write_text(controller, encoding="utf-8")


def run(root, runtime, session=None):
    marker = runtime / "session-smoke.ok"
    marker.unlink(missing_ok=True)
    args = [str(runtime / "NoContent.exe"), "--session-smoke", "--session-smoke-frames",
            "100" if session else "1000", "--gi", "off", "--trace"]
    if session:
        args += ["--session", session]
    subprocess.run(args, cwd=runtime, check=True, timeout=30, env=dict(
        os.environ, NC_USERDATA=str(root / "profile"), NC_DIAGNOSTICS_QUIET="1"))
    session = marker.read_text(encoding="utf-8").strip()
    entities = json.loads((root / "profile" / "sessions" / session / "session.json").read_text(
        encoding="utf-8"))["entities"]
    log = (root / "profile" / "logs" / "nocontent.log").read_text(encoding="utf-8", errors="replace")
    rows = event_rows(game_log(root))
    assert not [r for r in rows if r["level"] in {"ERROR", "FATAL"}], log[-3000:]
    times = [float(r["message"]) for r in rows if r.get("operation") == "world_update_cpu_ms"]
    if times:
        times = sorted(times[15:])
        if times:
            print(f"world CPU p50={median(times):.3f} ms p95={times[int((len(times)-1)*.95)]:.3f} ms", flush=True)
    print(*[s[s.find("SCALE "):] for s in log.splitlines() if "SCALE " in s], flush=True)
    return session, entities, log


def check(backend, scene, count, baseline=None, reopen=False):
    root, runtime = package(backend, "Release", f"scaling-{scene}-{count}")
    if baseline:
        shutil.copy2(baseline, runtime / "NoContent.exe")
    print(f"{backend} {scene} {count} {'before' if baseline else 'after'} ({root})", flush=True)
    fixture(root, scene, count)
    session, state, log = run(root, runtime)
    assert len(state) == count, (len(state), log[-3000:])
    marker = {"chairs": "chair_woke", "pile": "pile_contacts", "cells": "grid_advanced"}[scene]
    assert "SCALE " + marker in log, log[-3000:]
    if reopen:
        _, restored, _ = run(root, runtime, session)
        assert [(e["id"], e["color"]) for e in state] == [(e["id"], e["color"]) for e in restored]
    print("PASS", flush=True)


if __name__ == "__main__":
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("backend", choices=("gl", "vk"))
    cli.add_argument("scene", choices=("chairs", "pile", "cells"))
    cli.add_argument("count", type=int)
    cli.add_argument("--baseline", type=Path)
    cli.add_argument("--reopen", action="store_true")
    args = cli.parse_args()
    check(args.backend, args.scene, args.count, args.baseline, args.reopen)
