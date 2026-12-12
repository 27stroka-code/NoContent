"""Own hidden native session. Test copy invokes mod callbacks, never OS input."""
from pathlib import Path
import argparse,json,os,shutil,subprocess,time
HOOK=r"""
local original=mod
local baselineStore
local age,caseAge,index,launched,done,caseTick=0,0,1,false,false,0
return {on_start=original.on_start,on_update=function(dt)
 if original.on_update then original.on_update(dt)end
 age=age+dt;caseAge=caseAge+dt
 if age>.15 and not launched and not done then
  records={};caseTick=nc.physics.diagnostics().tick
  assert(routes['action:case'..index]);routes['action:case'..index]({data={phase='pressed'}})
  assert(routes['action:next']);routes['action:next']({data={phase='pressed'}});launched=true;caseAge=0
 end
 if launched and caseAge>1.4 then
  assert(#nc.physics.get_snapshot().bodies==3,'three_actual_lab_bodies')
  local hit
  for _,event in ipairs(records)do
   if event.tick>caseTick and ((index>=5 and event.kind=='joint_broken') or (index<5 and event.kind=='impact_energy'and(event.joint_contact_partition_samples or 0)>0))then hit=event;break end
  end
  assert(hit,'actual_native_spring_case_'..index)
  if index>=5 then
   assert(hit.break_energy_available==1 and hit.break_retired_potential>0,'retired_store_known')
   assert(math.abs(hit.break_retired_potential-hit.break_unresolved_loss-hit.break_released_motion)<0.0001,'retired_store_accounted')
   assert(hit.break_damage_allocation==0,'no_second_budget')
   if index==5 then assert(hit.break_released_motion==0,'default_no_recoil');baselineStore=hit.break_retired_potential
   else
    assert(baselineStore and math.abs(baselineStore-hit.break_retired_potential)<0.001,'matched_baseline_store')
    assert(hit.break_release_status==1 and hit.break_released_motion>0 and hit.break_released_motion<=hit.break_requested_motion,'measured_bounded_recoil')
    assert(math.abs(hit.break_requested_motion-hit.break_retired_potential*.75)<0.0001,'recoil_fraction')
   end
   print('PASS break lab case '..index..' retired='..hit.break_retired_potential..' unresolved='..hit.break_unresolved_loss..' motion='..hit.break_released_motion)
  else
   assert((hit.joint_solver_work_samples or 0)>0 and (hit.joint_contact_remainder_samples or 0)>0,'actual_constraint_work_trace')
   assert(hit.damage_allocation==0 and (math.floor(hit.energy_limitations)&32)~=0,'no_estimate_funds_damage')
   print('PASS contact lab case '..index..' midpoint='..hit.joint_contact_midpoint_work..' remainder='..hit.joint_contact_remainder_work..' warm='..hit.joint_solver_warm_start_work..' velocity='..hit.joint_solver_velocity_work)
  end
  index=index+1;launched=false
  if index>6 then
   assert(nc.files.write('native-pass.txt','PASS native contact lab: all six actual case/N callbacks, three bodies after reset, measured constraint work and residual events, bounded recoil, retirement journal and zero damage budget',''))
   done=true
  end
 end
end}
"""
PREFIX=r"""local routes,records={},{}
local original_nc=nc
local nc=setmetatable({events=setmetatable({on=function(name,fn)
 routes[name]=fn
 return original_nc.events.on(name,function(e)
  if name=='physics:result'then records[#records+1]=e.data end
  return fn(e)
 end)
end},{__index=original_nc.events})},{__index=original_nc})
local function production()
"""
def main():
 p=argparse.ArgumentParser();p.add_argument('--backend',required=True,choices=['gl','vk']);p.add_argument('--capture',action='store_true');a=p.parse_args()
 root=Path(__file__).resolve().parents[1];qa=root.parent/f'NoContent-build/spring-contact-native/{a.backend}';qa.mkdir(parents=True,exist_ok=True)
 if not(qa/'assets').exists():subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
 shutil.copyfile(root.parent/f'NoContent-build/{a.backend}/Release/NoContent.exe',qa/'NoContent.exe')
 for name in ['physics_contact_lab','physics_inspector']:shutil.copytree(root/'mods'/name,qa/'mods'/name,dirs_exist_ok=True)
 mod=qa/'mods/physics_contact_lab';manifest=json.loads((mod/'manifest.json').read_text(encoding='utf-8'));manifest['capabilities'].append('session_files');(mod/'manifest.json').write_text(json.dumps(manifest),encoding='utf-8')
 entry=mod/'client/main.lua';entry.write_text(PREFIX+entry.read_text(encoding='utf-8')+'\nend\nlocal mod=production()\n'+HOOK,encoding='utf-8')
 user=qa/'userdata';session=user/'sessions/contact';session.mkdir(parents=True,exist_ok=True)
 shutil.copyfile(root/'tools/spring-contact-session.json',session/'session.json')
 settings={'version':1,'volume':0,'sensitivity':1,'backend':a.backend,'language':'en','width':1280,'height':720,'fullscreen':False,'vsync':True,'world_gi':0,'gi_smoothing':0,'taa':False}
 (user/'settings.json').write_text(json.dumps(settings));(qa/'nocontent.portable').write_text('Isolated contact lab QA')
 marker=session/'physics_contact_lab/native-pass.txt'
 for file in [marker,qa/'nocontent.log',qa/'nocontent-errors.log',qa/'native-qa-saved.ok',qa/'native-qa-exit.request',qa/'native-qa-capture.request',qa/'room-preview.png']:
  if file.exists():file.unlink()
 startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
 process=subprocess.Popen([str(qa/'NoContent.exe'),'--session','contact'],cwd=qa,env=dict(os.environ,NC_USERDATA=str(user),NC_NATIVE_SESSION_QA='1'),startupinfo=startup)
 try:
  deadline=time.monotonic()+60;requested=False
  while time.monotonic()<deadline:
   log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace')if(qa/'nocontent.log').exists()else''
   if process.poll()is not None or '[MOD_ERROR]'in log:break
   if marker.exists():
    if not a.capture or(qa/'room-preview.png').exists():break
    if not requested:(qa/'native-qa-capture.request').write_text('own framebuffer');requested=True
   time.sleep(.02)
  log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace');errors=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace')
  if not marker.exists()or'[MOD_ERROR]'in log or'[ERROR]'in errors:raise RuntimeError(log[-6000:]+'\n'+errors)
  print(marker.read_text());print(qa)
  (qa/'native-qa-exit.request').write_text('save own test session');process.wait(timeout=15);assert(qa/'native-qa-saved.ok').exists()
 finally:
  if process.poll()is None:process.kill()
  process.wait(timeout=10)
if __name__=='__main__':main()
