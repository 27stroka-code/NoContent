"""Isolated Windows captures and wall-clock measurements. Uses the real session renderer."""
import argparse, json, os, shutil, subprocess, tempfile, time
from pathlib import Path
root=Path(__file__).resolve().parents[1]
cli=argparse.ArgumentParser()
cli.add_argument('backend',choices=['gl','vk'])
cli.add_argument('scene',choices=['room','empty','island','sunset','lamp','pod','materials'])
cli.add_argument('output',type=Path)
cli.add_argument('--width',type=int,default=1280)
cli.add_argument('--fps',type=int,default=0)
cli.add_argument('--loops',type=int,default=0)
cli.add_argument('--gi',type=int,default=0)
cli.add_argument('--taa',action='store_true')
cli.add_argument('--sequence',action='store_true')
cli.add_argument('--bench',action='store_true')
a=cli.parse_args()
out=a.output.resolve()
out.mkdir(parents=True,exist_ok=True)
tag=a.backend+'-'+a.scene
build=root.parent/'NoContent-build/doriax085'/a.backend/'Release'
island=a.scene in ('island','sunset')
with tempfile.TemporaryDirectory(prefix='nc-visual-') as tmp:
    qa=Path(tmp)
    user=qa/'userdata'
    session=user/'sessions/check'
    session.mkdir(parents=True)
    (qa/'mods').mkdir()
    for name in ('assets','lua'):
        subprocess.run(['cmd','/c','mklink','/J',str(qa/name),str(build/name)],check=True,capture_output=True)
    shutil.copyfile(build/'NoContent.exe',qa/'NoContent.exe')
    (qa/'nocontent.portable').touch()
    mods={'empty':[],'room':['chair'],'lamp':['physics_lamp'],'pod':['signal_pod'],'materials':['physics_friction_lab']}.get(a.scene,['skybox'])
    for name in mods:
        path=root/('examples/physics-visual' if name=='signal_pod' else 'mods')/name
        shutil.copytree(path,qa/'mods'/name)
        script=qa/'mods'/name/'client/main.lua'
        s=script.read_text(encoding='utf-8')
        if a.scene=='sunset':s=s.replace('sun_preset=1','sun_preset=2')
        if name=='chair':
            s+='\n'
            i=s.rfind('\nreturn {')
            assert i>0
            s=s[:i]+'\nlocal mod = {'+s[i+len('\nreturn {'):] + """
local prev=mod.on_start
mod.on_start=function()
    if prev then prev() end
    assert(nc.spawn("chair.wooden_chair",0,0,-.8))
end
return mod
"""
        if a.scene=='materials':
            s="""return {on_start=function()
    for i,name in ipairs({"wood","steel","rubber","matte_wood"}) do
        local material="core:"..name
        local id=assert(nc.physics.create_body{prefab="physics_friction_lab.box",
            position={(i-2.5)*1.12,.41,-1.2}, material=material})
        assert(nc.entity.set_material(id,material))
    end
end}"""
        if a.scene=='pod':
            manifest=script.parent.parent/'manifest.json'
            m=json.loads(manifest.read_text(encoding="utf-8-sig"))
            m["capabilities"].append("world_lighting")
            manifest.write_text(json.dumps(m))
            s=s.replace("on_update=function()", "on_update=function(dt)").replace("local pod, dock","local pod, dock, light, age\n").replace("dock = restore", """
        age=0
        light=assert(nc.lighting.create("moving",{experimental_version=0,units="cd",intensity=42,
            range=4,x=0,y=1.6,z=.8,r=1,g=.45,b=.16,gi=false}))
        dock = restore""").replace("if not configured then","""
        age=age+dt
        assert(nc.lighting.patch(light,{experimental_version=0,x=2*math.sin(3*age)}))
        if age>2.5 then age=0 drop() end
        if not configured then""")
        script.write_text(s,encoding='utf-8')
    data=dict(version=1,id='check',name='Studio',world_type='mod' if island else 'standard',
        world_preset='skybox.floating_island' if island else '',mods=mods,
        room=dict(x=37,y=30,z=24,ceiling=False,sun_preset=1) if island else dict(x=16,y=5,z=16,ceiling=True,sun_preset=1),
        autosave_minutes=5,updated='2026-12-12 00:00',has_snapshot=False,entities=[],
        player=dict(position=[-13,1,7] if island else [0,.95,3],yaw=0,pitch=.06 if island else .15,crouched=False))
    (session/'session.json').write_text(json.dumps(data))
    (user/'settings.json').write_text(json.dumps(dict(version=1,backend=a.backend,width=a.width,height=a.width*9//16,
        fullscreen=False,volume=0,sensitivity=1,language='en',vsync=False,taa=a.taa,world_gi=a.gi,
        performance=dict(fps_limit=a.fps))))
    env=dict(os.environ,NC_USERDATA=str(user),NC_NATIVE_SESSION_QA='1',NC_VISUAL_CHECK='1',NC_DIAGNOSTICS_QUIET='1')
    startup=subprocess.STARTUPINFO()
    startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow=0 if a.bench else 1
    proc=subprocess.Popen([qa/'NoContent.exe','--session','check'],env=env,cwd=qa,startupinfo=startup)
    def wait(cond):
        end=time.monotonic()+35
        while True:
            try:
                if cond():return
            except (PermissionError,FileNotFoundError):
                pass  # WGC can still hold an exclusive handle while encoding.
            if proc.poll() is not None or time.monotonic()>end:raise RuntimeError('QA timeout/exit '+str(proc.poll()))
            time.sleep(.005)
    def command(name):
        p=qa/'visual-check.request'
        (qa/'queue').write_text(name)
        (qa/'queue').rename(p)
        wait(lambda:not p.exists())
    def shot(name):
        if a.bench:return
        p=qa/'room-preview.png'
        p.unlink(missing_ok=True)
        (qa/'native-qa-capture.request').touch()
        wait(lambda:p.exists() and p.stat().st_size>100 and p.read_bytes().endswith(b'IEND\xaeB\x60\x82'))
        shutil.copyfile(p,out/(tag+'-'+name+'.png'))
    def measure(name):
        for i in range(a.loops):
            p=qa/'visual-ms.txt'
            p.unlink(missing_ok=True)
            command('measure')
            wait(lambda:p.exists() and p.stat().st_size>40)
            p.replace(out/(tag+'-'+name+str(i)+'.txt'))
    try:
        command('closed')
        time.sleep(1.7 if island else .95)
        shot('world')
        measure('world')
        command('open')
        time.sleep(.55)
        shot('windows')
        measure('windows')
        if a.sequence:
            for j,act in enumerate(['close','show','minimize','restore','maximize','normal','resize','focus','drag','release']):
                if act=='close':
                    for _ in range(10):
                        command('rapid')
                        time.sleep(.015)
                command(act)
                for k in range(4):
                    time.sleep(.012)
                    shot('seq%02d'%(j*4+k))
                time.sleep(.18)
            shot('end')
        (qa/'native-qa-exit.request').touch()
        assert proc.wait(timeout=12)==0
        assert "[MOD_ERROR]" not in (user/"logs/nocontent.log").read_text(encoding="utf-8",errors="replace")
        print(tag,'pass')
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
        log=user/'logs/nocontent.log'
        if log.exists():shutil.copyfile(log,out/(tag+'.log'))
        for p in (user/'logs/mod-diagnostics.jsonl',qa/'nocontent-errors.log'):
            if p.exists() and p.stat().st_size:print(p.read_text(encoding='utf-8',errors='replace')[-600:])
