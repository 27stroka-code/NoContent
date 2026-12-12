"""Exercise the sample through the real Lua bridge and isolated Windows renderer."""
import argparse
import json
import os
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHECK = """
local phase, age, frames = 0, 0, 0
local sawFall, sawBlend, sawSpin, previousWeight = false, false, false, 0
local low, high = 10, 0
local lastY, lastQ, samples = nil, nil, 0
local lastBodyY, unchangedTicks, betweenTicks = nil, 0, 0
return {
    on_start=demo.on_start,
    on_update=function(dt)
        demo.on_update(dt)
        if not configured or phase == 9 then return end
        local state=assert(visual.state(pod))
        local body=assert(nc.get_entity(pod))
        age=age+dt
        frames=frames+1
        if frames>2 then low=math.min(low,dt) high=math.max(high,dt) end
        if phase==0 then
            local ok,err=visual.play(pod,"MissingClip",.2)
            assert(not ok and err:find("MissingClip") and err:find("animation_clip_not_found"),err)
            ok,err=visual.set_model(pod,"signal_pod.missing")
            assert(not ok and err:find("signal_pod.missing"),err)
            assert(not visual.set_transform(pod,{0,0,0},{0,0,0},-1))
            assert(not visual.play(pod,"Signal",11))
            assert(state.clip=="Folded" and body.mass==2)
            phase=1
        elseif phase==1 then
            local ref=assert(visual.state(dock))
            assert(math.abs(ref.position.y-1.43)<.001 and ref.scale==.9,"local offset/scale")
            assert(math.abs(nc.get_entity(dock).position.y-1.35)<.001,"physics feedback")
            assert(math.abs(math.abs(ref.rotation.y)-math.sin(math.rad(9)))<.001,"local rotation")
            if body.velocity.y<-.3 then
                sawFall=true
                if lastY then
                    assert(state.position.y<=lastY+.001 and state.position.y>=body.position.y-.001,"fall overshoot")
                    local moved=state.position.y<lastY-.00001
                    if moved then samples=samples+1 end
                    if body.position.y==lastBodyY then
                        unchangedTicks=unchangedTicks+1
                        if moved then betweenTicks=betweenTicks+1 end
                    end
                end
                lastY,lastBodyY=state.position.y,body.position.y
            end
            if landed then
                assert(sawFall and samples>2,"no visible fall")
                if unchangedTicks>10 then
                    assert(betweenTicks>unchangedTicks*.5,"render stuck on fixed steps")
                end
                -- Lua dt is capped at 50ms. Compare against the actual clip clock on capture stalls.
                if previousWeight<.999 then
                    assert(math.abs(state.weight-math.min(1,state.time/.55))<.1,
                        string.format("fade timing %.4f at %.4f s",state.weight,state.time))
                end
                assert(visual.play(pod,"Signal",.55))
                assert(state.clip=="Signal")
                assert(state.weight>=previousWeight-.001,"fade restarted")
                previousWeight=state.weight
                if state.weight>.05 and state.weight<.95 then sawBlend=true end
                if state.weight>.999 and body.sleeping and age>2 then
                    assert(sawBlend and state.playing,"clip not blended")
                    assert(nc.files.write("settled.txt","ready"))
                    phase=2
                end
            end
        elseif phase==2 and nc.files.read("resume.txt") then
            assert(visual.play(pod,"Folded",.45))
            assert(nc.set_position(pod,1.9,2.4,-1))
            phase=3
        elseif phase==3 then
            assert(math.abs(state.position.x-1.9)<.001 and math.abs(state.position.y-2.4)<.02,"teleport trailed")
            assert(not body.sleeping,"body still asleep")
            assert(nc.physics.apply_angular_impulse(pod,{0,5,0}))
            assert(visual.set_model(dock,"signal_pod.parked"))
            age=0
            phase=4
        elseif phase==4 then
            local q=state.rotation
            assert(math.abs(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z-1)<.002,"rotation not unit")
            if lastQ then
                local dot=math.abs(q.w*lastQ.w+q.x*lastQ.x+q.y*lastQ.y+q.z*lastQ.z)
                assert(dot>.7,"rotation jump")
            end
            lastQ=q
            if math.abs(q.y)>.2 and math.abs(body.angular_velocity.y)>5 then sawSpin=true end
            if age>.18 then
                assert(sawSpin,"no high speed rotation")
                assert(visual.state(dock).prefab=="signal_pod.parked")
                assert(nc.get_entity(dock).prefabId=="signal_pod.dock")
                assert(not visual.play(dock,"Signal"))
                assert(visual.set_model(dock,"signal_pod.dock"))
                assert(visual.play(pod,"Signal",.31))
                phase=5
            end
        elseif phase==5 and age>.7 then
            assert(state.clip=="Signal" and state.weight>.99,"interrupted fade")
            assert(visual.state(dock).clip=="Folded")
            assert(nc.remove(dock))
            phase=6
        elseif phase==6 then
            assert(not visual.state(dock),"stale ID")
            assert(nc.files.write("pass.txt",string.format("frames=%d fall_samples=%d moving_between_ticks=%d/%d dt=%.5f..%.5f",frames,samples,betweenTicks,unchangedTicks,low,high)))
            phase=9
        end
    end
}
"""

def run(backend, limit, capture, demo=False, package=None):
    build = ROOT.parent / "NoContent-build/doriax085" / backend / "Release"
    with tempfile.TemporaryDirectory(prefix="signal-pod-") as folder:
        qa = Path(folder)
        runtime = qa/"userdata"
        session = runtime/"sessions/bench"
        files = session/"signal_pod"
        files.mkdir(parents=True)
        for directory in ("assets","lua"):
            subprocess.run(["cmd","/c","mklink","/J",str(qa/directory),str(build/directory)],
                           check=True, capture_output=True)
        shutil.copyfile(build/"NoContent.exe",qa/"NoContent.exe")
        (qa/"nocontent.portable").touch()
        mod = qa/"mods/signal_pod"
        if package:
            mod.parent.mkdir()
            shutil.copyfile(package,mod.with_suffix(".zip"))
        else:
            shutil.copytree(ROOT/"examples/physics-visual/signal_pod",mod)
        if not demo:
            lua = mod/"client/main.lua"
            lua.write_text(lua.read_text(encoding="utf-8").replace("\nreturn {\n","\nlocal demo = {\n")+CHECK,encoding="utf-8")
        (session/"session.json").write_text(json.dumps({
            "version":1,"id":"bench","name":"Signal Pod","world_type":"standard",
            "mods":["signal_pod"],"room":{"x":16,"y":5,"z":16,"ceiling":True,"sun_preset":1},
            "autosave_minutes":5,"updated":"2026-12-12 00:00","has_snapshot":False,
            "player":{"position":[0,.95,4],"yaw":0,"pitch":.055,"crouched":False},"entities":[]}))
        (runtime/"settings.json").write_text(json.dumps({
            "version":1,"backend":backend,"width":960,"height":540,"fullscreen":False,"volume":0,
            "sensitivity":1,"language":"en","vsync":False,"taa":False,"world_gi":0,
            "performance":{"fps_limit":limit}}))
        status=subprocess.STARTUPINFO()
        status.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        status.wShowWindow=int(bool(capture or demo))
        env=dict(os.environ,NC_USERDATA=str(runtime))
        if not demo or capture:
            env.update(NC_NATIVE_SESSION_QA="1",NC_DIAGNOSTICS_QUIET="1")
        process=subprocess.Popen([str(qa/"NoContent.exe"),"--session","bench"],cwd=qa,startupinfo=status,
            env=env)
        def wait(path):
            timeout=time.monotonic()+14
            while time.monotonic()<timeout and process.poll() is None:
                if (runtime/"logs/mod-diagnostics.jsonl").exists() and "runtime_error" in (runtime/"logs/mod-diagnostics.jsonl").read_text(encoding="utf-8",errors="replace"):
                    raise RuntimeError("Lua failure")
                if path.exists() and path.stat().st_size:
                    return
                time.sleep(.025)
            raise RuntimeError(f"Missing {path.name}, exit {process.poll()}")
        try:
            if capture:
                capture.mkdir(parents=True,exist_ok=True)
                wait(files/"beacon.txt")
                time.sleep(.13)
                for i in range(10):
                    frame=qa/"room-preview.png"
                    frame.unlink(missing_ok=True)
                    (qa/"native-qa-capture.request").touch()
                    wait(frame)
                    time.sleep(.085)
                    data=frame.read_bytes()
                    assert data.endswith(b"IEND\xaeB\x60\x82")
                    (capture/f"{backend}-{i:02}.png").write_bytes(data)
            if demo and not capture:
                if process.wait():
                    raise RuntimeError("Demo exited with an error")
                return
            if not demo:
                wait(files/"settled.txt")
                (files/"resume.txt").write_text("go")
                wait(files/"pass.txt")
                print(backend,limit,(files/"pass.txt").read_text())
            (qa/"native-qa-exit.request").touch()
            assert process.wait(timeout=10)==0
        except Exception:
            for name in ("nocontent.log","mod-diagnostics.jsonl"):
                path=runtime/"logs"/name
                if path.exists():
                    print(path.read_text(encoding="utf-8",errors="replace")[-1800:])
            raise
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()

if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("backend",choices=("gl","vk"))
    cli.add_argument("--limit",type=int,default=0)
    cli.add_argument("--capture",type=Path)
    cli.add_argument("--demo",action="store_true",help="Play the unmodified sample. With --capture, save frames and exit.")
    cli.add_argument("--package",type=Path,help="Use a packed Signal Pod ZIP in demo mode")
    args=cli.parse_args()
    if args.package and not args.demo:
        cli.error("--package requires --demo")
    run(args.backend,args.limit,args.capture,args.demo,args.package)
