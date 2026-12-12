from pathlib import Path
import os,json,shutil,subprocess,csv,statistics,argparse
ROOT=Path(r'C:\NoContent');BUILD=Path(r'C:\NoContent-build')
p=argparse.ArgumentParser();p.add_argument('--backend',default='gl');p.add_argument('--height',type=float,default=0);p.add_argument('--tag',default='prototype');p.add_argument('--baseline',action='store_true');p.add_argument('--resume',action='store_true');p.add_argument('--mod',type=Path,default=ROOT/'mods/parkour');p.add_argument('--view',choices=['player','panorama','down'],default='player');p.add_argument('--capture-vk',action='store_true');p.add_argument('--plain',action='store_true');a=p.parse_args()
route=json.loads((a.mod/'data/route.json').read_text());node=min(route['nodes'],key=lambda n:abs(n['y']-a.height))
if a.height>=route['height']:node=dict(route['finish'],id=len(route['nodes'])-1)
qa=BUILD/'parkour-qa'/f'{a.tag}-{a.backend}-{int(a.height)}';qa.mkdir(parents=True,exist_ok=True)
for name,path in [('assets',ROOT/'assets')]:
 target=qa/name;target.parent.mkdir(parents=True,exist_ok=True)
 if not target.exists():subprocess.run(['cmd','/c','mklink','/J',str(target),str(path)],capture_output=True,check=True)
shutil.copytree(a.mod,qa/'mods/parkour',dirs_exist_ok=True)
# QA-only fixed observer avoids hidden-window mouse recentering changing captures.
look=route['nodes'][min(node['id']+1,len(route['nodes'])-1)]
camera="assert(nc.camera.set_mode{experimental_version=0,mode='fixed',body_control=true,position={x=%s,y=%s,z=%s},target={x=%s,y=%s,z=%s}})"%(node['x'],node['y']+2.4,node['z'],look['x'],look['y']+1.,look['z'])
if a.view=='panorama':camera="assert(nc.camera.set_mode{experimental_version=0,mode='fixed',body_control=true,position={x=95,y=%s,z=110},target={x=0,y=%s,z=0}})"%(node['y']+48,node['y']+30)
if a.view=='down':camera="assert(nc.camera.set_mode{experimental_version=0,mode='fixed',body_control=true,position={x=%s,y=%s,z=%s},target={x=0,y=%s,z=0}})"%(node['x']+6,node['y']+2.4,node['z']+6,node['y']-180)
manifest=qa/'mods/parkour/manifest.json';m=json.loads(manifest.read_text(encoding='utf-8'));m['capabilities'].append('camera_control');manifest.write_text(json.dumps(m),encoding='utf-8')
entry=qa/'mods/parkour/client/main.lua';entry.write_text(entry.read_text(encoding='utf-8').replace('on_start=function()', 'on_start=function() '+camera),encoding='utf-8')
if a.baseline:
 mod=qa/'mods/qacamera';(mod/'client').mkdir(parents=True,exist_ok=True)
 (mod/'manifest.json').write_text(json.dumps(dict(id='qacamera',name='QA Camera',version='1.0.0',apiVersion=1,dependencies=[],clientEntry='client/main.lua',content=[],capabilities=['camera_control'])))
 (mod/'client/main.lua').write_text('return {on_start=function() '+camera+' end}')

shutil.copy2(BUILD/a.backend/'Release/NoContent.exe',qa/'NoContent.exe');(qa/'nocontent.portable').touch()
user=qa/'userdata';session=user/'sessions/parkourcheck';session.mkdir(parents=True,exist_ok=True)
record={'version':1,'id':'parkourcheck','name':'Parkour QA','world_type':'custom' if a.baseline else 'mod','world_preset':'' if a.baseline else 'parkour.ascent','room':{'x':128,'y':32 if a.baseline else 128,'z':128,'ceiling':False,'sun_preset':1},'mods':['qacamera'] if a.baseline else ['parkour'],'mod_options':{},'autosave_minutes':5,'updated':'2026-11-07 12:00','has_snapshot':True,'player':{'position':[node['x'],node['y']+.95,node['z']],'yaw':node['id']*.12+1.57,'pitch':-.1,'crouched':False},'entities':[]}
if not a.resume:(session/'session.json').write_text(json.dumps(record),encoding='utf-8')
if a.plain:
 record['mod_options']={'parkour':{'art_style':False}}
 (session/'session.json').write_text(json.dumps(record),encoding='utf-8')
(user/'settings.json').write_text(json.dumps({'version':1,'volume':0,'language':'ru','sensitivity':1,'backend':a.backend,'width':1280,'height':720,'fullscreen':False,'vsync':False,'world_gi':0,'gi_smoothing':0,'taa':True,'cinematic_post':False}),encoding='utf-8')
env=dict(os.environ,NC_USERDATA=str(user),NC_GI_PROFILE='1',NC_TEST_SIZE='1280x720',NC_MOVEMENT_JUMP_CHECK='1')
startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
args=[str(qa/'NoContent.exe'),'--session','parkourcheck','--session-smoke','--session-smoke-frames','2000']
if a.backend=='gl' or a.capture_vk:args+=['--graphics-capture']
r=subprocess.run(args,cwd=qa,env=env,startupinfo=startup,timeout=120)
log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace');err=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace') if (qa/'nocontent-errors.log').exists() else ''
print('\n'.join(line for line in log.splitlines() if any(word in line for word in ['[PARKOUR]','[MOVEMENT_JUMP]','[MOD_ERROR]'])))
if err.strip():print('ERROR_LOG:',err[-2500:])
if r.returncode or '[ERROR]' in err or '[BOOT] game ready' not in log or 'MOD_ERROR' in log or '[MOVEMENT_JUMP]' not in log or (not a.baseline and '[PARKOUR] ready' not in log):raise SystemExit('Native run failed: '+str(qa))
files=list(qa.glob('world-gi-metrics.csv'))+list(user.glob('world-gi-metrics.csv'));summary={'backend':a.backend,'height':a.height,'baseline':a.baseline}
if files:
 with files[0].open() as f:rows=list(csv.DictReader(f))[500:]
 rows=[r for r in rows if float(r['frame_gpu_ms'])>0]
 if rows:summary.update(samples=len(rows),gpu_ms=statistics.mean(float(r['frame_gpu_ms'])for r in rows),frame_ms=statistics.mean(float(r['frame_ms'])for r in rows))
(qa/'summary.json').write_text(json.dumps(summary,indent=2));print(summary)
