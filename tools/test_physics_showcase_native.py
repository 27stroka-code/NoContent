"""Exercise the actual showcase Lua, Jolt and renderer in isolated sessions.

No keyboard/mouse is injected into user windows. Only the test copy wraps the
registered callbacks. Production Lua has no QA automation or recording hooks.
"""
import argparse, json, os, shutil, subprocess, time
from pathlib import Path

PREFIX = r'''local actual_nc=nc
local routes,records,emissions,sounds={},{},{},{}
local beamCount=0
local nc=setmetatable({events=setmetatable({on=function(name,fn)
 routes[name]=fn
 return actual_nc.events.on(name,function(e)
  if name=="physics:result" then
   local d=e.data
   assert(d.event_version==1 and d.presentation_seed and d.presentation_seed>0,"physics_event_contract")
   if d.kind=="fracture" or d.kind=="spall" or d.kind=="joint_broken" or d.kind=="damage" or d.kind=="impact_energy" or d.kind=="fluid_enter" then
    records[#records+1]=d
    if d.kind=="joint_broken" then print("QA_BREAK force="..d.force.." tick="..d.tick) end
   end
  end
  return fn(e)
 end)
end},{__index=actual_nc.events}),ui=setmetatable({particles=function(spec)
 local ok,err=actual_nc.ui.particles(spec)
 if ok then emissions[spec.kind]=(emissions[spec.kind] or 0)+spec.count end
 return ok,err
end,beam=function(...)
 local ok,err=actual_nc.ui.beam(...)
 if ok then beamCount=beamCount+1 end
 return ok,err
end,sound=function(path,volume)
 local ok,err=actual_nc.ui.sound(path,volume)
 if ok then sounds[path]=(sounds[path] or 0)+1 end
 return ok,err
end},{__index=actual_nc.ui})},{__index=actual_nc})
local function production()
'''

SUFFIX = r'''
end
local mod=production()
local clock,step,captured=0,1,false
local mode="@MODE@"
local wallStyle="@WALL_STYLE@"
local compact=@COMPACT@
local actions=mode=="water" and {{.15,"water"},{2,"next"}}
 or mode=="structure" and {{.15,"chain"},{2,"next"},{4,"load"},{6,"load"},{8,"load"},{10,"load"},{12,"load"},{14,"load"}}
 or {{.25,"next"}}
local stop=mode=="water" and 12 or mode=="structure" and 22 or 4
local fixture
if mode=="baseline" and wallStyle=="Graphic" then actions={{.15,"wall_style"},{.25,"next"}} end
if compact then table.insert(actions,1,{.1,"debris_budget"}) end
if mode=="hull" then actions={};stop=2 end
if mode=="early" then stop=.51 end
if mode=="tour" then actions={{.1,"camera"},{.3,"camera"},{.4,"diagnostics"},{.5,"diagnostics"},{.7,"replay"}};stop=40 end
if @RESTORE@ then actions={};stop=2 end
local function verifyVisualRouter()
 local selected,seed,segments=0,0,0
 local capture={
  particles=function(spec) seed=spec.seed;return true end,
  beam=function(...) for _,value in ipairs({...}) do assert(value==value,"visual_finite_beam") end;segments=segments+1;return true end,
  sound=function(path) selected=path;return true end,
 }
 local style={segments=8,color={1,1,1},width=.02,lifetime=.2}
 local layer={kind="dust",count=16,size=.1,lifetime=.4,opacity=.8,color={1,1,1},spread={1,1,1},
  outward=1,rise=1,drag=0,gravity=0,expansion=0}
 local recipes={
  {event="impact",sound="fallback"},
  {event="impact",material="core:steel",other_material="core:concrete",sound="pair",ring=style,layers={layer}},
  {event="fluid_enter",sound="water"},
 }
 assert(nc.physics_visual.version==1)
 local router=nc.physics_visual.new(recipes,"Low",capture)
 local e={event_version=1,kind="impact",sequence=1,presentation_seed=17,point={x=0,y=0,z=0},
  normal={x=0,y=1,z=0},material="core:steel",other_material="core:concrete"}
 assert(router:present(e) and selected=="pair" and seed==17 and segments>=6,"visual_specific_material_pair")
 assert(not router:present(e),"visual_duplicate")
 e.sequence=2;e.other_material=nil
 assert(router:present(e) and selected=="fallback","visual_material_fallback")
 e.sequence=3;e.kind="fluid_enter"
 assert(router:present(e) and selected=="water","visual_event_kind")
 e.sequence=4;e.event_version=99
 assert(not router:present(e),"visual_event_version")
 e.event_version=1
 local another=nc.physics_visual.new(recipes,"Low",capture)
 e.kind="impact";e.other_material="core:concrete"
 for i=5,30 do e.sequence=i;assert(another:present(e)) end
 local stats=another:stats()
 assert(stats.limited>0 and stats.sounds==0 and stats.particles<=64 and stats.beams<=12,"visual_shared_quality_budgets")
 return "visual_api=pair, fallback, fluid kind, seed, deduplication, version, shared budgets"
end
local function verify()
 local snapshot=nc.physics.get_snapshot();local result={"PASS mode="..mode,"bodies="..#snapshot.bodies}
 if @RESTORE@ then
  assert(nc.session.get_state().restored,"actual_saved_session_reloaded")
  assert(#nc.physics.get_instances()>0,"server_models_restored")
  local report=assert(nc.files.read("showcase-report.txt"))
  local expected=mode=="water" and 2 or (mode=="structure" or mode=="tour") and 3 or 1
  assert(report:find("stage="..expected,1,true),"selected_scene_persisted")
  if mode=="water" then
   local restored=false
   for _,e in ipairs(snapshot.bodies) do
    local t=nc.physics.get_thermal(e.entity)
    if t then
     local f=assert(nc.physics.get_fluid(e.entity))
     assert(f.volume_entity>0 and t.temperature_k>=293.15 and t.temperature_k<315,"restored_fluid_cooling")
     restored=true
    end
   end
   assert(restored,"restored_thermal_body")
  end
  if mode=="early" then
   local moved=0
   for _,e in ipairs(snapshot.bodies) do
    local b=nc.physics.get_body(e.entity)
    if e.prefab:find("physics_exam.fr_",1,true)==1 and b.motion=="dynamic" and math.abs(b.position.z+4)>.3 then moved=moved+1 end
   end
   assert(moved>=3,"saved_fracture_continues_after_reload")
  end
  if compact then
   local groups, retained=0,0
   for _,e in ipairs(snapshot.bodies) do
    if e.prefab:find("physics_exam.fr_",1,true)==1 and nc.physics.get_body(e.entity).motion=="dynamic" then
     retained=retained+1
     if e.prefab:find("_group_",1,true) then groups=groups+1 end
    end
   end
   assert(groups>=1 and retained<=6,"compound_debris_survives_session_reload")
   assert(report:find("server_debris_budget=6",1,true),"compact_limit_restored")
   result[#result+1]=string.format("restored_groups=%d retained=%d",groups,retained)
  end
  result[#result+1]="saved_session_models_and_scene_restored"
 elseif mode=="early" then
  assert(#snapshot.bodies>20,"save_during_actual_fracture")
 elseif mode=="hull" then
  local b=assert(nc.physics.get_body(fixture));print("QA_HULL y="..b.position.y.." vy="..b.velocity.y)
  assert(b.position.y<2,"free_hull_drops_under_gravity")
 elseif mode=="support_center" or mode=="support_edge" then
  local damage,event,audit
  for _,d in ipairs(records) do
   if d.kind=="damage" and d.normal_speed>10 then damage=d end
   if d.kind=="fracture" then event=d end
  end
  assert(damage and damage.energy_complete==1,"real_contact_with_measured_energy")
  for _,d in ipairs(records) do if d.kind=="impact_energy" and d.impact_ledger_id==damage.impact_ledger_id then audit=d end end
  assert(audit,"final_energy_audit_published")
  assert(audit.fracture_work+audit.fragment_motion<=audit.damage_allocation+.1,"damage_and_debris_same_budget")
  local before=audit.kinetic_before+audit.external_work+audit.numerical_gain
  local after=audit.kinetic_after+audit.damping_loss+audit.other_loss+audit.fracture_work+audit.fragment_motion+audit.unresolved_loss
  assert(math.abs(before-after)<.1,"native_energy_balance")
  if mode=="support_center" then assert(event and event.detached_fragments>0,"centre_actual_breach")
  else assert(not event and damage.max_damage<1,"support_reduces_bending_damage") end
  result[#result+1]="kinetic_before="..audit.kinetic_before.." kinetic_after="..audit.kinetic_after
  result[#result+1]="damage="..damage.max_damage.." support_influence="..damage.support_influence.." tensile_Pa="..damage.tensile_stress
  result[#result+1]="allocation="..audit.damage_allocation.." surface_work="..audit.fracture_work.." fragment_motion="..audit.fragment_motion
  result[#result+1]="other_loss="..audit.other_loss.." unresolved_loss="..audit.unresolved_loss
 elseif mode=="baseline" then
  local event
  for _,d in ipairs(records) do if d.kind=="fracture" then event=d end end
  assert(event and event.irregular==1 and event.release_energy>0,"prepared_fracture_with_impulse")
  assert(event.detached_fragments>1 and event.detached_fragments<24,"local_breach")
  if compact then
   assert(event.detached_fragments<=6 and event.detached_pieces>event.detached_fragments
      and event.grouped_debris>0 and event.retained_debris<=6,"compacted_physical_debris")
   assert(event.release_impulse_sum<=event.release_impulse_limit+.01,"compound_momentum_limit")
   result[#result+1]=string.format("pieces=%d groups=%d retained=%d",event.detached_pieces,event.grouped_debris,event.retained_debris)
  end
  result[#result+1]="fragments="..event.detached_fragments.." energy="..event.release_energy.." spin_energy="..event.angular_energy
  local mass,moved,rotated=0,0,0
  for _,e in ipairs(snapshot.bodies) do if e.prefab:find("physics_exam.fr_",1,true)==1 then
   local b=nc.physics.get_body(e.entity);mass=mass+b.mass
   if b.motion=="dynamic" then
    if math.abs(b.position.z+4)>.3 then moved=moved+1 end
    if math.abs(b.rotation[2])+math.abs(b.rotation[3])+math.abs(b.rotation[4])>.1 then rotated=rotated+1 end
   end
  end end
  assert(math.abs(mass-8640)<.1,"concrete_mass_conserved")
  assert(moved>=3,"released_debris_really_leaves_panel");assert(rotated>=3,"real_fragment_tumbling")
  local report=assert(nc.files.read("showcase-report.txt"))
  assert(report:find("wall_impact_style="..wallStyle,1,true),"selected_style_played")
  assert(report:find("wall_impact_audio=1",1,true),"sound_resolved_by_native_renderer")
  local tick=tonumber(report:match("wall_impact_tick=(%d+)"))
  assert(tick==event.tick,"wall_cue_and_topology_share_server_tick")
  if wallStyle=="Concrete" then
   assert((emissions.dust or 0)>0 and (emissions.grit or 0)>0,"concrete_impact_effects")
   assert(sounds["audio/concrete.wav"]==1 and not sounds["audio/impact-pulse.wav"] and beamCount==0,"one_concrete_cue")
  else
   assert((emissions.spark or 0)>0 and beamCount>=6,"graphic_impact_effects")
   assert(sounds["audio/impact-pulse.wav"]==1 and not sounds["audio/concrete.wav"],"one_graphic_cue")
  end
  result[#result+1]="wall_style="..wallStyle.." tick="..tick.." beams="..beamCount
  result[#result+1]="concrete_mass="..mass
  result[#result+1]="fragments_outside_panel="..moved
 elseif mode=="water" then
  local wood,steel,rubber,concrete,plank=0,0,0,0,0
  for _,e in ipairs(snapshot.bodies) do
   local b=nc.physics.get_body(e.entity)
   local m=nc.entity.get_material(e.entity)
   if b.motion=="dynamic" then
    result[#result+1]=e.prefab.." mass="..b.mass.." y="..b.position.y
    if m.id=="core:steel" then steel=b.position.y;assert(steel<-.7,"steel_sinks")
    elseif m.id=="core:rubber" then rubber=b.position.y;assert(rubber<-.7,"solid_rubber_sinks")
    elseif m.id=="core:concrete" then concrete=b.position.y;assert(concrete<-.7,"concrete_sinks")
    elseif e.prefab=="physics_exam.show_plank" then plank=b.position.y;assert(plank>-.3,"plank_floats")
    else
     wood=b.position.y
     assert(wood>-.4 and b.position.z>.5,"wood_floats_and_flows")
     local t=assert(nc.physics.get_thermal(e.entity))
     assert(t.temperature_k>293.15 and t.temperature_k<315,"wood_cooled_by_water")
     local sample=assert(nc.physics.get_fluid(e.entity))
     assert(sample.volume_entity>0 and sample.submerged_fraction>.25 and sample.submerged_fraction<1,"wood_partly_submerged")
     result[#result+1]=string.format("wood_temperature=%.2fK drift=%.2fm immersion=%.2f",t.temperature_k,b.position.z+1.4,sample.submerged_fraction)
    end
   end
  end
  local entered={}
  for _,e in ipairs(records) do if e.kind=="fluid_enter" then entered[e.body]=true end end
  local count=0;for _ in pairs(entered) do count=count+1 end
  assert(count==5,"each_body_entered_fluid")
  assert((emissions.ripple or 0)>0 and (emissions.bubble or 0)>0,"water_effects")
 elseif mode=="structure" or mode=="tour" then
  local broken=0;for _,e in ipairs(records) do if e.kind=="joint_broken" then broken=broken+1 end end
  result[#result+1]="broken="..broken
  assert(broken>=2,"progressive_support_failures")
  local low=0;for _,e in ipairs(snapshot.bodies) do
   if e.prefab=="physics_exam.show_deck" then
    local b=nc.physics.get_body(e.entity);if b.position.y<1.8 then low=low+1 end
    result[#result+1]="deck y="..b.position.y.." v="..math.sqrt(b.velocity.x^2+b.velocity.y^2+b.velocity.z^2)
   end
  end
  assert(low>=3,"detached_structure_falls")
 end
 for kind,count in pairs(emissions) do result[#result+1]="particles_"..kind.."="..count end
 if mode=="baseline" then result[#result+1]=verifyVisualRouter() end
 assert(nc.files.write("showcase-native-pass.txt",table.concat(result,"\n")))
 print("SHOWCASE_NATIVE_PASS "..mode)
end
return {on_start=function()
 mod.on_start()
 if mode=="hull" then fixture=assert(nc.physics.create_body({prefab="physics_exam.fr_thin_15_d",position={4,4,0},material="core:concrete"})) end
end,on_save=mod.on_save,on_fixed_update=function(dt)
 mod.on_fixed_update(dt);clock=clock+dt
 if @CAPTURE@>0 and clock>=@CAPTURE@ and not captured then
  captured=true;assert(nc.files.write("capture-ready.txt","ready"))
 end
 if step<=#actions and clock>=actions[step][1] then
  if mode=="structure" and actions[step][2]=="next" then
   local failures=0;for _,d in ipairs(records) do if d.kind=="joint_broken" then failures=failures+1 end end
   assert(failures==0,"structure_must_hold_own_weight_before_N")
  end
  local action=actions[step][2];assert(routes["action:"..action])({data={phase="pressed"}});step=step+1
 end
 if step==#actions+1 and clock>stop then verify();step=step+1 end
end}
'''


def signal(path):
    pending=path.with_suffix('.pending')
    pending.touch()
    pending.replace(path)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--backend',choices=('gl','vk'),required=True)
    parser.add_argument('--mode',choices=('baseline','water','structure','hull','early','tour','support_center','support_edge'),default='baseline')
    parser.add_argument('--quality',choices=('Low','Medium','High','Ultra'),default='Medium')
    parser.add_argument('--wall-style',choices=('Concrete','Graphic'),default='Concrete',help='Switch style with the registered action before the baseline shot')
    parser.add_argument('--gi',type=int,choices=range(5),default=0)
    parser.add_argument('--capture-at',type=float,default=0)
    parser.add_argument('--compact',action='store_true',help='Use K to cap physical debris in the wall scene at six')
    parser.add_argument('--restore',action='store_true')
    parser.add_argument('--inspector',action='store_true',help='Load the real read-only Inspector alongside the showcase')
    parser.add_argument('--width',type=int,default=1280)
    parser.add_argument('--height',type=int,default=720)
    args=parser.parse_args();root=Path(__file__).resolve().parents[1]
    qa=root.parent/'NoContent-build/physics-showcase-native'/args.backend/f'{args.mode}-{args.quality}-gi{args.gi}'
    if args.wall_style!='Concrete':qa=qa.with_name(qa.name+'-graphic')
    if args.compact:
        if args.mode != 'baseline':
            parser.error('--compact requires --mode baseline')
        qa=qa.with_name(qa.name+'-compact')
    if (args.width,args.height)!=(1280,720):qa=qa.with_name(qa.name+f'-{args.width}x{args.height}')
    qa.mkdir(parents=True,exist_ok=True)
    if not (qa/'assets').exists():
        subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
    shutil.copyfile(root.parent/f'NoContent-build/{args.backend}/Release/NoContent.exe',qa/'NoContent.exe')
    (qa/'nocontent.portable').write_text('Isolated showcase QA\n',encoding='utf-8')
    mod=qa/'mods/physics_exam';shutil.copytree(root/'mods/physics_exam',mod,dirs_exist_ok=True)
    entry=mod/'client/main.lua'
    source=entry.read_text(encoding='utf-8')
    if args.mode in ('support_center','support_edge'):
        variant=9 if args.mode=='support_center' else 10
        source=source.replace('if not restoreState() then setup(1,1) end',f'if not restoreState() then setup(1,{variant}) end')
    entry.write_text(PREFIX+source+SUFFIX.replace('@MODE@',args.mode).replace('@WALL_STYLE@',args.wall_style).replace('@CAPTURE@',str(args.capture_at)).replace('@RESTORE@',str(args.restore).lower()).replace('@COMPACT@',str(args.compact).lower()),encoding='utf-8')
    user=qa/'userdata';session=user/'sessions/exam';session.mkdir(parents=True,exist_ok=True)
    fixture=json.loads((root/'tools/physics-exam-session.json').read_text(encoding='utf-8-sig'))
    if args.inspector:
        fixture['mods'].append('physics_inspector')
        inspector=qa/'mods/physics_inspector'
        shutil.copytree(root/'mods/physics_inspector',inspector,dirs_exist_ok=True)
        script=inspector/'client/main.lua'
        contents=script.read_text(encoding='utf-8')
        hook='''local qaChecked=false
return {on_update=function(dt)
 if not qaChecked then
  local bodies=assert(nc.physics.debug_bodies()).bodies
  if bodies[1] then
   local sample=assert(nc.physics.inspect(bodies[1].entity))
   assert(sample.owner=='physics_exam' and sample.body,'native_cross_owner_inspection')
   assert(not nc.physics.apply_force(bodies[1].entity,{1,0,0}),'debug_is_read_only')
   assert(nc.files.write('inspector-native-pass.txt','PASS real inspector + foreign body diagnostics',''))
   qaChecked=true
  end
 end
'''
        script.write_text(contents.replace('return {on_update=function(dt)',hook),encoding='utf-8')
    fixture['mod_options']={'physics_exam':{'effects_quality':args.quality}}
    if not args.restore:(session/'session.json').write_text(json.dumps(fixture),encoding='utf-8')
    # Remove only the isolated demo metadata, retaining any previous QA evidence.
    state=session/'physics_exam/showcase-state.txt'
    if state.exists() and not args.restore:state.unlink()
    if args.inspector:
        inspector_proof=session/'physics_inspector/inspector-native-pass.txt'
        if inspector_proof.exists():inspector_proof.unlink()
    (user/'settings.json').write_text(json.dumps({'version':1,'volume':0,'sensitivity':1,'backend':args.backend,
      'language':'ru','width':args.width,'height':args.height,'fullscreen':False,'vsync':True,'world_gi':args.gi,
      'gi_execution':'cpu','gi_light_rays':16,'gi_smoothing':1,'taa':False}),encoding='utf-8')
    marker=session/'physics_exam/showcase-native-pass.txt'
    if marker.exists():marker.unlink()
    for stale in (qa/'nocontent.log',qa/'nocontent-errors.log',qa/'room-preview.png',qa/'native-qa-saved.ok',qa/'native-qa-exit.request',qa/'native-qa-capture.request',marker.parent/'capture-ready.txt'):
        if stale.exists():stale.unlink()
    startup=subprocess.STARTUPINFO()
    if not args.capture_at or args.backend=='gl':
        startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
    env=dict(os.environ,NC_USERDATA=str(user),NC_NATIVE_SESSION_QA='1')
    process=subprocess.Popen([str(qa/'NoContent.exe'),'--session','exam'],cwd=qa,env=env,startupinfo=startup)
    try:
        deadline=time.monotonic()+90
        requested=False
        while time.monotonic()<deadline and (not marker.exists() or (args.capture_at and not (qa/'room-preview.png').exists())):
            if process.poll() is not None:break
            # A Lua error may leave an engine error dialog; stop only our process.
            log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace') if (qa/'nocontent.log').exists() else ''
            if '[MOD_ERROR]' in log or '[ERROR]' in log:break
            if args.capture_at and not requested and (marker.parent/'capture-ready.txt').exists():
                signal(qa/'native-qa-capture.request');requested=True
            time.sleep(.01)
        log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace')
        errors=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace')
        if not marker.exists() or '[MOD_ERROR]' in log or '[ERROR]' in errors or (args.capture_at and not (qa/'room-preview.png').exists()):
            relevant='\n'.join(line for line in log.splitlines() if '[MOD_ERROR]' in line or '[ERROR]' in line or 'QA_BREAK' in line)
            raise RuntimeError(f'{args.backend}/{args.mode}: exit={process.poll()}\n{relevant or log[-1500:]}\n{errors[-2000:]}')
        print(marker.read_text(encoding='utf-8'));print(qa)
        if args.inspector:
            proof=session/'physics_inspector/inspector-native-pass.txt'
            assert proof.exists(),'native_inspector_callback_did_not_run'
            print(proof.read_text(encoding='utf-8'))
        signal(qa/'native-qa-exit.request')
        process.wait(timeout=15)
        assert (qa/'native-qa-saved.ok').exists(),'native_session_save'
        if args.mode=='early' and not args.restore:
            saved=json.loads((session/'session.json').read_text(encoding='utf-8'))
            print('saved_opening_groups='+str(len(saved['physics']['contact_releases'])))
        metrics=qa/'native-qa-metrics.txt'
        if metrics.exists():print(metrics.read_text(encoding='utf-8'))
    finally:
        if process.poll() is None:process.kill()
        process.wait(timeout=10)


if __name__=='__main__':main()
