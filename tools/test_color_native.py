"""Own hidden game sessions; never injects OS input or captures another app."""
from pathlib import Path
import argparse,json,os,shutil,subprocess,time

HOOK=r'''
local actual=mod
local age,done=0,false
return {
 on_start=actual.on_start,
 on_update=function(dt)
  if actual.on_update then actual.on_update(dt)end
  age=age+dt
  if age>2 and not done then
   local frame=nc.physics.get_snapshot();assert(#frame.bodies==49,'actual_colour_display_bodies')
   local count=0
   for _,entry in ipairs(frame.bodies)do
    local material=nc.entity.get_material(entry.entity)
    assert(material.physics.density==1200,'colour_animation_changed_density')
    if material.id=='color_api_demo:animated'then
     assert(material.visual.base_color[1]~=nc.materials.get(material.id).visual.base_color[1],'material_colour_did_not_animate')
    end
    count=count+1
   end
   local lamp=nc.lighting.find('animated');assert(lamp,'real_demo_light')
   local state=nc.lighting.get(lamp).properties
   assert(state.intensity==100 and state.units=='cd' and state.color_space=='linear','light_colour_changed_power_or_space')
   local legacy=assert(nc.lighting.create('legacy_probe',{experimental_version=0,units='legacy',intensity=1,range=2}))
   assert(nc.lighting.set_color(legacy,nc.color.hex('#808080')))
   local legacyState=nc.lighting.get(legacy).properties
   assert(legacyState.units=='legacy'and legacyState.intensity==1 and legacyState.color_space=='linear','legacy_light_power_or_space')
   assert(math.abs(legacyState.r-.21586050011389926)<1e-6,'legacy_colour_double_decode')
   assert(nc.lighting.remove(legacy))
   assert(nc.lighting.get_profile().hdr_active,'actual_HDR_target_not_active')
   assert(nc.materials.get('color_api_demo:hdr_3').visual.emissive_color[3]==16,'HDR_material_clipped')
   assert(nc.files.write('native-pass.txt','PASS native Color API: 49 actual objects, animated paint/light, unchanged physics/power, HDR 16x',''))
   done=true
  end
 end
}
'''
def main():
 p=argparse.ArgumentParser();p.add_argument('--backend',choices=['gl','vk'],required=True);p.add_argument('--capture',action='store_true');p.add_argument('--restore',action='store_true');a=p.parse_args()
 root=Path(__file__).resolve().parents[1];qa=root.parent/f'NoContent-build/color-native/{a.backend}';qa.mkdir(parents=True,exist_ok=True)
 if not (qa/'assets').exists():subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
 shutil.copyfile(root.parent/f'NoContent-build/{a.backend}/Release/NoContent.exe',qa/'NoContent.exe')
 mod=qa/'mods/color_api_demo';shutil.copytree(root/'mods/color_api_demo',mod,dirs_exist_ok=True)
 manifest=json.loads((mod/'manifest.json').read_text(encoding='utf-8'));manifest['capabilities'].append('session_files');(mod/'manifest.json').write_text(json.dumps(manifest))
 entry=mod/'client/main.lua';entry.write_text('local function production()\n'+entry.read_text(encoding='utf-8')+'\nend\nlocal mod=production()\n'+HOOK,encoding='utf-8')
 user=qa/'userdata';session=user/'sessions/studio';session.mkdir(parents=True,exist_ok=True)
 fixture=json.loads((root/'tools/physics-exam-session.json').read_text(encoding='utf-8-sig'));fixture.update(id='studio',name='Color Studio QA',world_preset='color_api_demo.studio',mods=['color_api_demo'],mod_options={})
 if not a.restore:(session/'session.json').write_text(json.dumps(fixture),encoding='utf-8')
 settings={'version':1,'volume':0,'sensitivity':1,'backend':a.backend,'language':'en','width':1280,'height':720,'fullscreen':False,'vsync':True,'world_gi':0,'gi_execution':'cpu','gi_light_rays':16,'gi_smoothing':0,'taa':False}
 (user/'settings.json').write_text(json.dumps(settings));(qa/'nocontent.portable').write_text('Isolated Color API QA')
 marker=session/'color_api_demo/native-pass.txt'
 for file in [marker,qa/'nocontent.log',qa/'nocontent-errors.log',qa/'room-preview.png',qa/'native-qa-saved.ok',qa/'native-qa-exit.request',qa/'native-qa-capture.request']:
  if file.exists():file.unlink()
 startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
 process=subprocess.Popen([str(qa/'NoContent.exe'),'--session','studio'],cwd=qa,env=dict(os.environ,NC_USERDATA=str(user),NC_NATIVE_SESSION_QA='1'),startupinfo=startup)
 try:
  deadline=time.monotonic()+90;requested=False
  while time.monotonic()<deadline:
   log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace')if(qa/'nocontent.log').exists()else''
   if process.poll()is not None or '[MOD_ERROR]'in log:break
   if marker.exists():
    if not a.capture or(qa/'room-preview.png').exists():break
    if not requested:(qa/'native-qa-capture.request').write_text('own framebuffer');requested=True
   time.sleep(.02)
  log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace');errors=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace')
  if not marker.exists()or'[MOD_ERROR]'in log or'[ERROR]'in errors:raise RuntimeError(log[-5000:]+'\n'+errors)
  if a.capture:assert(qa/'room-preview.png').exists(),'own GL capture failed'
  print(marker.read_text());print(qa)
  (qa/'native-qa-exit.request').write_text('save isolated colour session');process.wait(timeout=15);assert(qa/'native-qa-saved.ok').exists()
 finally:
  if process.poll()is None:process.kill()
  process.wait(timeout=10)
if __name__=='__main__':main()
