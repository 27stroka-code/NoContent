"""Reproduce the exam's water/chain action transitions in the actual renderer.

Only the isolated test copy wraps registered action callbacks. The shipped mod
has no automatic inputs or recording hooks. No input is sent to a user window.
"""
import argparse
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

PREFIX = '''local actual_nc = nc
local routes = {}
local fracture,spall,dust,crackSegments=0,0,0,0
local topJoint,chainBreaks,chainImpulses,lastBreakForce=nil,0,0,0
local nc = setmetatable({events=setmetatable({on=function(name,fn)
    routes[name]=fn
    return actual_nc.events.on(name,function(e)
        if name=="physics:result" and e.data.kind=="fracture" then
            assert(e.data.detached_fragments==9,"large_fragment_plus_eight_chips")
            fracture=fracture+1
        elseif name=="physics:result" and e.data.kind=="spall" then
            assert(e.data.detached_fragments==8 and e.data.hole==0,"surface_spall_keeps_backing")
            spall=spall+1
        elseif name=="physics:result" and e.data.kind=="joint_broken" then
            chainBreaks=chainBreaks+1;lastBreakForce=e.data.force
        end
        return fn(e)
    end)
end},{__index=actual_nc.events}),ui=setmetatable({effect=function(kind,...)
    local ok=actual_nc.ui.effect(kind,...)
    if kind=="debris_dust" then assert(ok,"dust_effect_rejected");dust=dust+1 end
    return ok
end},{__index=actual_nc.ui}),world=setmetatable({set_region=function(region)
    local ok,err=actual_nc.world.set_region(region)
    if region.id=="wall_cracks" then assert(ok,err);crackSegments=#region.instances end
    return ok,err
end,remove_region=function(id)
    local ok,err=actual_nc.world.remove_region(id)
    if id=="wall_cracks" then crackSegments=0 end
    return ok,err
end},{__index=actual_nc.world}),physics=setmetatable({create_joint=function(spec)
    local h,err=actual_nc.physics.create_joint(spec)
    if h and spec.break_force and spec.break_force>0 then topJoint=h end
    return h,err
end,apply_impulse=function(id,value)
    local ok,err=actual_nc.physics.apply_impulse(id,value)
    if ok then chainImpulses=chainImpulses+1 end
    return ok,err
end},{__index=actual_nc.physics})},{__index=actual_nc})
local function original_mod()
'''
SUFFIX = '''
end
local mod=original_mod()
local age,step=0,1
local measurements={}
local actions={
    {.15,"water"},{3.5,"next"},{7.5,"wall"},{8.0,"next"},
    {10.0,"chain"},{10.4,"next"},{10.7,"load"},{12.5,"next"},
    {13.0,"water"},{13.3,"next"}
}
local function woodHeights(held)
    local wood={}
    for _,b in ipairs(nc.physics.get_snapshot().bodies) do
        if b.prefab=="physics_exam.wood" then
            local body=assert(nc.physics.get_body(b.entity))
            assert(body.position.y==body.position.y,"finite_wood_position")
            if held then assert(math.abs(body.position.y-3.6)<.01,"wood_held_before_N")
            else assert(body.position.y<2.8,"wood_did_not_fall_after_delayed_N") end
            wood[#wood+1]={x=body.position.x,y=body.position.y,mass=body.mass}
        end
    end
    assert(#wood==3,"three_wood_bodies")
    table.sort(wood,function(a,b) return a.x<b.x end)
    for i,b in ipairs(wood) do measurements[#measurements+1]=string.format("wood_%d held=%s y=%.4f mass=%.4f",i,tostring(held),b.y,b.mass) end
end
local function wallResult()
    assert(fracture==1 and dust==1,"fracture_and_dust_required")
    local large,small,static=0,0,0
    local mass=0
    for _,b in ipairs(nc.physics.get_snapshot().bodies) do
        if b.prefab:find("physics_exam.static_",1,true)==1 then static=static+1
        elseif b.prefab:find("physics_exam.dynamic_",1,true)==1 then large=large+1
        elseif b.prefab:find("physics_exam.corner_",1,true)==1 or b.prefab:find("physics_exam.edge_",1,true)==1 then small=small+1 end
        if b.prefab~="physics_exam.steel_cube" then mass=mass+nc.physics.get_body(b.entity).mass end
    end
    assert(static==3 and large==1 and small==8,"real_large_and_small_fragment_bodies")
    assert(math.abs(mass-8640)<.1,"wall_mass_preserved")
    measurements[#measurements+1]="wall large=1 small=8 static=3 dust=1 mass="..mass
end
return {on_start=mod.on_start,on_fixed_update=function(dt)
    mod.on_fixed_update(dt);age=age+dt
    if step<=#actions and age>=actions[step][1] then
        local name=actions[step][2]
        if step==2 then woodHeights(true) end
        if step==3 then woodHeights(false) end
        if step==5 then wallResult() end
        assert(routes["action:"..name])({data={phase="pressed"}})
        print("EXAM_TRANSITION "..step.." "..name)
        step=step+1
    end
    if step==#actions+1 and age>16.5 then
        local snapshot=nc.physics.get_snapshot()
        assert(#snapshot.bodies==6,"water_scene_expected_six_bodies")
        woodHeights(false)
        assert(nc.files.write("transition-smoke.txt","PASS delayed_N large_fragment chips dust texture transitions\\n"..table.concat(measurements,"\\n")))
        print("EXAM_TRANSITION_PASS")
        step=step+1
    end
end}
'''

MID_SUFFIX = '''
end
local mod=original_mod()
local age,step=0,1
local actions={.2,2,2.2,4,4.2,8,8.2,10,10.2,12,12.2}
return {on_start=mod.on_start,on_fixed_update=function(dt)
    mod.on_fixed_update(dt);age=age+dt
    if step<=#actions and age>=actions[step] then
        assert(routes["action:next"])({data={phase="pressed"}})
        step=step+1
    end
    if step==#actions+1 and age>15 then
        assert(fracture==1 and spall==1 and dust==2,"high_and_mid_impacts_are_different")
        assert(crackSegments>20,"visible_persistent_crack_region")
        local small,static,large,mass,backing,cube=0,0,0,0,nil,nil
        for _,b in ipairs(nc.physics.get_snapshot().bodies) do
            local body=assert(nc.physics.get_body(b.entity))
            if b.prefab=="physics_exam.steel_cube" then cube=b.entity
            else
                mass=mass+body.mass
                if body.motion=="static" then static=static+1 else small=small+1 end
                if b.prefab:find("physics_exam.dynamic_",1,true)==1 then large=large+1 end
                if b.prefab:find("physics_exam.spall_backing_",1,true)==1 then backing=body.position end
            end
        end
        assert(static==5 and small==8 and large==0,"mid_speed_detaches_only_surface_chips")
        assert(math.abs(mass-8640)<.1,"mid_speed_wall_mass_preserved")
        assert(backing and cube,"backing_exists")
        local hits=assert(nc.physics.query({kind="ray",origin={backing.x,backing.y,-3.4},direction={0,0,-1},distance=1,ignore=cube}))
        assert(#hits>0,"damaged_wall_still_blocks_queries")
        assert(nc.files.write("mid-impact-smoke.txt","PASS mid_speed cracks="..crackSegments.." small=8 static=5 large=0 dust=1 wall_blocks=true mass="..mass))
        print("EXAM_MID_IMPACT_PASS")
        step=step+1
    end
end}
'''


CHAIN_SUFFIX = '''
end
local mod=original_mod()
local age,step=0,1
local actions={{.15,"chain"},{3.5,"next"},{6.0,"chain"},{9.0,"load"}}
local bottom,startY,maxSpeed=nil,0,0
local results={}
local function captureChain()
    local y=math.huge
    for _,b in ipairs(nc.physics.get_snapshot().bodies) do
        if b.prefab=="physics_exam.link" then
            local state=nc.physics.get_body(b.entity)
            if state.position.y<y then y=state.position.y;bottom=b.entity end
        end
    end
    assert(bottom,"five_link_chain_created");startY=y;maxSpeed=0
end
local function verifyHeld(expected)
    local j=assert(nc.physics.get_joint(topJoint))
    assert(not j.broken and chainImpulses==expected,"no_automatic_chain_load")
    local b=assert(nc.physics.get_body(bottom))
    assert(math.abs(b.position.y-startY)<.05,"chain_holds_before_command")
end
local function verifyReleased(count,key)
    local j=assert(nc.physics.get_joint(topJoint))
    local b=assert(nc.physics.get_body(bottom))
    assert(chainImpulses==count and chainBreaks==count and j.broken,"one_command_really_breaks_joint")
    assert(lastBreakForce>550,"solver_load_exceeds_strength")
    assert(b.position.y<startY-.7 and maxSpeed>1,"detached_chain_really_moves_and_falls")
    results[#results+1]=string.format("%s load: breaks=%d impulses=%d force=%.2fN y=%.3f->%.3f max_speed=%.3f",key,chainBreaks,chainImpulses,lastBreakForce,startY,b.position.y,maxSpeed)
end
return {on_start=mod.on_start,on_fixed_update=function(dt)
    mod.on_fixed_update(dt);age=age+dt
    if bottom then
        local b=nc.physics.get_body(bottom)
        if b then maxSpeed=math.max(maxSpeed,math.sqrt(b.velocity.x^2+b.velocity.y^2+b.velocity.z^2)) end
    end
    if step<=#actions and age>=actions[step][1] then
        if step==2 then verifyHeld(0) end
        if step==3 then verifyReleased(1,"N") end
        if step==4 then verifyHeld(1) end
        local key=actions[step][2]
        assert(routes["action:"..key])({data={phase="pressed"}})
        if key=="chain" then captureChain() end
        step=step+1
    end
    if step==#actions+1 and age>11.5 then
        verifyReleased(2,"B")
        assert(nc.files.write("chain-load-smoke.txt","PASS chain loads, actual breaks and falling parts\\n"..table.concat(results,"\\n")))
        print("EXAM_CHAIN_LOAD_PASS");step=step+1
    end
end}
'''

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--backend', choices=('gl', 'vk'), required=True)
    parser.add_argument('--mid-impact', action='store_true')
    parser.add_argument('--chain-load', action='store_true')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    qa = root.parent / ('NoContent-build/physics-exam-chain-load' if args.chain_load else 'NoContent-build/physics-exam-mid-impact' if args.mid_impact else 'NoContent-build/physics-exam-transitions') / args.backend
    qa.mkdir(parents=True, exist_ok=True)
    if not (qa / 'assets').exists():
        subprocess.run(['cmd', '/c', 'mklink', '/J', str(qa / 'assets'), str(root / 'assets')],
                       check=True, capture_output=True)
    (qa / 'nocontent.portable').write_text('Isolated exam transition regression\n')
    shutil.copyfile(root.parent / f'NoContent-build/{args.backend}/Release/NoContent.exe', qa / 'NoContent.exe')
    mod = qa / 'mods/physics_exam'
    shutil.copytree(root / 'mods/physics_exam', mod, dirs_exist_ok=True)
    entry = mod / 'client/main.lua'
    entry.write_text(PREFIX + entry.read_text(encoding='utf-8') + (CHAIN_SUFFIX if args.chain_load else MID_SUFFIX if args.mid_impact else SUFFIX), encoding='utf-8')
    user = qa / 'userdata'
    session = user / 'sessions/exam'
    session.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(root / 'tools/physics-exam-session.json', session / 'session.json')
    (user / 'settings.json').write_text(json.dumps({
        'version': 1, 'volume': 0, 'sensitivity': 1,
        'backend': args.backend, 'language': 'ru',
        'width': 1280, 'height': 720, 'fullscreen': False, 'vsync': True, 'world_gi': 1,
        'gi_execution': 'cpu', 'gi_light_rays': 16, 'gi_smoothing': 1, 'taa': False}))
    marker = session / ('physics_exam/chain-load-smoke.txt' if args.chain_load else 'physics_exam/mid-impact-smoke.txt' if args.mid_impact else 'physics_exam/transition-smoke.txt')
    if marker.exists():
        marker.unlink()
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    env = dict(os.environ, NC_USERDATA=str(user), NC_TEST_SIZE='1280x720')
    # A normal isolated session has no frame-count timeout or screenshot/focus
    # hooks. Hidden rendering can exceed 2000 frames before sleeping bodies wake.
    process = subprocess.Popen([str(qa / 'NoContent.exe'), '--session', 'exam'],
                               cwd=qa, env=env, startupinfo=startup)
    status = None
    try:
        deadline = time.monotonic() + 90
        while not marker.exists() and time.monotonic() < deadline:
            status = process.poll()
            if status is not None:
                break
            time.sleep(.2)
        log = (qa / 'nocontent.log').read_text(encoding='utf-8', errors='replace')
        errors = (qa / 'nocontent-errors.log').read_text(encoding='utf-8', errors='replace')
        if not marker.exists() or '[MOD_ERROR]' in log or '[ERROR]' in errors or 'Cannot create runtime shape' in log:
            raise RuntimeError(f'{args.backend}: exit={status}\n{log[-10000:]}\n{errors[-2000:]}')
        print(args.backend + ': ' + marker.read_text(encoding="utf-8"))
        print(qa)
    finally:
        if process.poll() is None:
            process.kill()  # Only the process created above, using isolated QA data.
        process.wait(timeout=10)


if __name__ == '__main__':
    main()
