"""Isolated native FPEI test. Calls actual mod callbacks; no OS input or desktop capture."""
from pathlib import Path
import argparse,json,os,shutil,subprocess,time
PREFIX=r'''local original_nc=nc
local routes,simulated={}, {0,0,-9}
local nc=setmetatable({player=setmetatable({get_state=function()
 local p=original_nc.player.get_state();p.cursor=false;p.feet={x=simulated[1],y=0,z=simulated[3]};p.position={x=simulated[1],y=.95,z=simulated[3]};p.eye={x=simulated[1],y=1.8,z=simulated[3]}
 local tx,tz=simulated[3]<0 and -2 or 1.4,simulated[3]<0 and -2.2 or(simulated[3]<3 and 2 or 4.4)
 local dx,dy,dz=tx-p.eye.x,1.25-p.eye.y,tz-p.eye.z;local l=math.sqrt(dx*dx+dy*dy+dz*dz);p.direction={x=dx/l,y=dy/l,z=dz/l};return p
end},{__index=original_nc.player}),events=setmetatable({on=function(name,fn)routes[name]=fn;return original_nc.events.on(name,fn)end},{__index=original_nc.events})},{__index=original_nc})
local function production()
'''
HOOK=r'''
local stage,elapsed=0,0
local function interact()assert(routes['action:operate']);routes['action:operate']({data={phase='pressed'}})end
local function body(name)
 for _,b in ipairs(nc.physics.get_snapshot().bodies)do if b.prefab=='fpei_plot.'..name then return nc.physics.get_body(b.entity)end end
 error('missing body '..name)
end
local function joint(name)
 local b=body(name)
 for _,j in ipairs(nc.physics.get_joints())do if j.b==b.entity or j.b==b.id then return j end end
 -- Body samples expose id as entity; fallback via snapshot.
 for _,b0 in ipairs(nc.physics.get_snapshot().bodies)do if b0.prefab=='fpei_plot.'..name then for _,j in ipairs(nc.physics.get_joints())do if j.b==b0.entity then return j end end end end
 error('missing joint '..name)
end
local function nextStage(n)stage=n;elapsed=0 end
return {on_start=function()
 mod.on_start()
end,on_fixed_update=mod.on_fixed_update,on_save=mod.on_save,on_update=function(dt)
 if mod.on_update then mod.on_update(dt)end
 elapsed=elapsed+dt
 if stage==0 and elapsed>.8 then assert(nc.files.write('phase-emergency.txt','ready'));nextStage(1)
 elseif stage==1 and elapsed>2 then assert(nc.files.write('phase-cable.txt','ready'));nextStage(12)
 elseif stage==12 and elapsed>2 then
  local plug=body('plug').position;simulated={plug.x+.1,0,plug.z-.1};nextStage(14)
 elseif stage==14 and elapsed>1 then routes['action:camera_next']({data={phase='pressed'}});simulated={-2.1,0,-5.1};nextStage(2)
 elseif stage==2 then
  if tonumber(nc.files.read('checkpoint.txt')or'0')>=1 then simulated={-2.196,0,-3.911};nextStage(13)
  elseif elapsed>20 then error('native cable failed to dock')end
 elseif stage==13 and elapsed>.6 then
  assert(nc.files.write('phase-prompt.txt','ready'));if elapsed>2 then interact();nextStage(3)end
 elseif stage==3 and elapsed>2 then
  assert(tonumber((nc.files.read('checkpoint.txt')))==2,'native power progression')
  routes['action:camera_next']({data={phase='pressed'}})
  assert(nc.files.write('phase-powered.txt','ready'));nextStage(4)
 elseif stage==4 and elapsed>2 then simulated={1.1,0,4.4};interact();nextStage(5)
 elseif stage==5 and elapsed>7 then
  assert(body('door').position.y<2,'wrong arm opened native door')
  assert(math.abs(joint('plate').coordinate)<.16,'wrong arm sustained plate depression')
  print('FPEI NATIVE WRONG ARM PASS angle='..joint('plate').coordinate)
  interact();nextStage(6)
 elseif stage==6 and elapsed>6 then simulated={1.1,0,2};interact();nextStage(7)
 elseif stage==7 and elapsed>5 then simulated={1.1,0,4.4};interact();nextStage(8)
 elseif stage==8 then
  if body('door').position.y>5.05 then
   print('FPEI NATIVE LONG ARM PASS door_y='..body('door').position.y)
   routes['action:camera_next']({data={phase='pressed'}});assert(nc.files.write('phase-open.txt','ready'));nextStage(9)
  elseif elapsed>22 then error('native long arm failed to open door angle='..joint('plate').coordinate..' y='..body('door').position.y)end
 elseif stage==9 and elapsed>2 then simulated={0,0,12};nextStage(10)
 elseif stage==10 and elapsed>.5 then
  assert(tonumber((nc.files.read('checkpoint.txt')))==4,'native exit checkpoint')
  assert(nc.files.write('native-pass.txt','PASS FPEI native: cable docking, lights, wrong arm rejected, physical interlock/door and exit checkpoint'))
  nextStage(11)
 end
end}
'''
RESUME=r"""
local elapsed=0
return {on_start=mod.on_start,on_fixed_update=mod.on_fixed_update,on_save=mod.on_save,on_update=function(dt)
 elapsed=elapsed+dt
 if elapsed>1 then
  assert(tonumber((nc.files.read('checkpoint.txt')))==4,'checkpoint preserved')
  local open=false
  for _,b in ipairs(nc.physics.get_snapshot().bodies)do if b.prefab=='fpei_plot.door' then open=b.position.y>5 end end
  assert(open,'restored door stays open')
  assert(nc.files.write('native-pass.txt','PASS FPEI native restart: checkpoint preserved and door remains physically open'))
 end
end}
"""
PROMPT_CHECK=r"""
local elapsed=0
return {on_start=function()mod.on_start();routes['action:camera_next']({data={phase='pressed'}})end,on_fixed_update=mod.on_fixed_update,on_save=mod.on_save,on_update=function(dt)
 elapsed=elapsed+dt;simulated={-2.196,0,-3.911}
 if elapsed>.6 then assert(nc.files.write('phase-prompt.txt','ready'))end
 if elapsed>2 then assert(nc.files.write('native-pass.txt','PASS FPEI prompt render fixture'))end
end}
"""

POWER_RECOVERY=r"""
local elapsed,operated=0,false
return {on_start=mod.on_start,on_fixed_update=mod.on_fixed_update,on_save=mod.on_save,on_update=function(dt)
 elapsed=elapsed+dt;simulated={-2.196,0,-3.911}
 if elapsed>.8 and not operated then
  assert(tonumber((nc.files.read('checkpoint.txt')))==1,'connected checkpoint must survive reload')
  assert(routes['action:operate']);routes['action:operate']({data={phase='pressed'}});operated=true
 elseif elapsed>1.3 then
  assert(tonumber((nc.files.read('checkpoint.txt')))==2,'front-side power lever did not restore lights')
  local lamp=assert(nc.lighting.get(assert(nc.lighting.find('lamp3'))));assert(lamp.properties.intensity>0,'main light remains off')
  local own=0
  for _,b in ipairs(nc.physics.get_snapshot().bodies)do if b.prefab:sub(1,10)=='fpei_plot.'then own=own+1 end end
  assert(own==54,'duplicate or missing scene bodies: '..own)
  assert(nc.files.write('native-pass.txt','PASS FPEI real snapshot: 54 bodies, connected cable, front-side F restores power'))
 end
end}
"""

def main():
 p=argparse.ArgumentParser();p.add_argument('--backend',choices=['gl','vk'],required=True);p.add_argument('--resume-check',action='store_true');p.add_argument('--power-recovery',action='store_true');p.add_argument('--session-file',type=Path);p.add_argument('--prompt-check',action='store_true');a=p.parse_args();resume=a.resume_check or a.power_recovery or a.prompt_check
 root=Path(__file__).resolve().parents[1];qa=root.parent/'NoContent-build/fpei-native'/(a.backend+'-session' if a.session_file else a.backend);qa.mkdir(parents=True,exist_ok=True)
 if not(qa/'assets').exists():subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
 shutil.copyfile(root.parent/f'NoContent-build/{a.backend}/Release/NoContent.exe',qa/'NoContent.exe')
 shutil.copytree(root/'mods/fpei_plot',qa/'mods/fpei_plot',dirs_exist_ok=True)
 entry=qa/'mods/fpei_plot/client/main.lua';entry.write_text(PREFIX+entry.read_text(encoding='utf-8-sig')+'\nend\nlocal mod=production()\n'+(PROMPT_CHECK if a.prompt_check else POWER_RECOVERY if a.power_recovery else RESUME if a.resume_check else HOOK),encoding='utf-8')
 user=qa/'userdata';session=user/'sessions/fpei';session.mkdir(parents=True,exist_ok=True)
 if a.session_file:shutil.copyfile(a.session_file,session/'session.json')
 elif not resume:shutil.copyfile(root/'tools/fpei-session.json',session/'session.json')
 s=json.loads((session/'session.json').read_text(encoding='utf-8'));s['id']='fpei';s['mods']=s['mods'] if a.session_file else ['fpei_plot'];(session/'session.json').write_text(json.dumps(s),encoding='utf-8')
 if resume and not a.session_file:assert len(s.get('entities',[]))>=50,'Resume fixture must contain saved physical bodies'
 for name in s['mods']:
  source=root/'mods'/name;link=qa/'mods'/name
  if name!='fpei_plot'and source.is_dir():shutil.copytree(source,link,dirs_exist_ok=True)
 (user/'settings.json').write_text(json.dumps({'version':1,'volume':0,'sensitivity':1,'backend':a.backend,'language':'ru','width':1280,'height':720,'fullscreen':False,'vsync':True,'world_gi':0,'gi_smoothing':0,'taa':True}))
 (qa/'nocontent.portable').write_text('FPEI isolated QA')
 own=session/'fpei_plot';own.mkdir(exist_ok=True)
 for path in [*own.glob('*.txt'),qa/'nocontent.log',qa/'nocontent-errors.log',qa/'native-qa-saved.ok',qa/'native-qa-exit.request',qa/'native-qa-capture.request',qa/'room-preview.png']:
  if path.exists() and not(resume and path.name=='checkpoint.txt'):path.unlink()
 if a.power_recovery or a.prompt_check:(own/'checkpoint.txt').write_text('1')
 startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
 env=dict(os.environ,NC_USERDATA=str(user),NC_NATIVE_SESSION_QA='1',NC_WORLD_HUD_QA='1')
 if not resume:env['NC_FIXED_CAMERA_INPUT_QA']='1'
 process=subprocess.Popen([str(qa/'NoContent.exe'),'--session','fpei'],cwd=qa,env=env,startupinfo=startup)
 captured=set();pending=None;deadline=time.monotonic()+105
 try:
  while time.monotonic()<deadline:
   log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace')if(qa/'nocontent.log').exists()else''
   if process.poll()is not None or '[MOD_ERROR]'in log:break
   if a.backend=='gl'and(not resume or a.prompt_check):
    if pending and (qa/'room-preview.png').exists():shutil.copy2(qa/'room-preview.png',qa/(pending+'.png'));captured.add(pending);pending=None
    if not pending:
     for phase in (['prompt']if a.prompt_check else ['emergency','cable','prompt','powered','open']):
      if phase not in captured and(own/f'phase-{phase}.txt').exists():
       if(qa/'room-preview.png').exists():(qa/'room-preview.png').unlink()
       (qa/'native-qa-capture.request').write_text('own framebuffer');pending=phase;break
   if(own/'native-pass.txt').exists()and((resume and not a.prompt_check)or a.backend!='gl'or len(captured)==(1 if a.prompt_check else 5)):break
   time.sleep(.03)
  log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace');errors=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace')
  if not(own/'native-pass.txt').exists()or'[MOD_ERROR]'in log or'[ERROR]'in errors:raise RuntimeError('process_exit='+str(process.poll())+'\n'+log[-7000:]+'\n'+errors)
  if not resume:assert log.count('[FIXED_CAMERA_INPUT]')==2,'actual low/high FPS camera input checks missing'
  (qa/('prompt-run.log'if a.prompt_check else 'power-recovery-run.log'if a.power_recovery else 'resume-run.log'if a.resume_check else 'full-run.log')).write_text(log,encoding='utf-8')
  print((own/'native-pass.txt').read_text());print(qa)
  (qa/'native-qa-exit.request').write_text('save own test session');process.wait(timeout=15);assert(qa/'native-qa-saved.ok').exists()
 finally:
  if process.poll()is None:process.kill()
  process.wait(timeout=10)
if __name__=='__main__':main()
