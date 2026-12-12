from pathlib import Path
import csv,json,os,shutil,subprocess,statistics
root=Path(r'C:\NoContent'); build=Path(r'C:\NoContent-build')
for backend in ('gl','vk'):
 qa=build/'postprocess-cylinder-hdr-probe'/backend;qa.mkdir(parents=True,exist_ok=True)
 if not (qa/'assets').exists():subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
 shutil.copyfile(build/backend/'Release/NoContent.exe',qa/'NoContent.exe')
 shutil.copytree(root/'mods/cylinder',qa/'mods/cylinder',dirs_exist_ok=True)
 mod=qa/'mods/cylinder'; manifest=mod/'manifest.json'; data=json.loads(manifest.read_text(encoding='utf-8'));data['capabilities'].append('world_lighting');manifest.write_text(json.dumps(data),encoding='utf-8')
 entry=mod/'client/main.lua';source=entry.read_text(encoding='utf-8');source=source.replace('  active=true', '  assert(nc.lighting.set_profile{experimental_version=0,units=\"legacy\",hdr=true,exposure=1,ambient=.42,fog=true,fog_r=.69,fog_g=.79,fog_b=.90,fog_start=110,fog_end=128})\n  active=true',1);entry.write_text(source,encoding='utf-8')
 (qa/'nocontent.portable').write_text('Isolated Cylinder baseline')
 user=qa/'userdata';session=user/'sessions/postprocessbaseline';session.mkdir(parents=True,exist_ok=True)
 record={'version':1,'id':'postprocessbaseline','name':'Cylinder baseline','world_type':'mod','world_preset':'cylinder.day_cylinder','room':{'x':16,'y':5,'z':16,'ceiling':False,'sun_preset':1},'mods':['cylinder'],'mod_options':{},'autosave_minutes':5,'updated':'2026-11-05 12:00','has_snapshot':False,'player':{'position':[0,.95,3.4],'yaw':3.14159265,'pitch':-.12,'crouched':False},'entities':[]}
 (session/'session.json').write_text(json.dumps(record),encoding='utf-8')
 (user/'settings.json').write_text(json.dumps({'version':1,'volume':0,'sensitivity':1,'backend':backend,'language':'ru','width':1280,'height':720,'fullscreen':False,'vsync':False,'world_gi':2,'gi_execution':'cpu','gi_light_rays':16,'gi_smoothing':2,'taa':True}),encoding='utf-8')
 env=dict(os.environ,NC_USERDATA=str(user),NC_GI_PROFILE='1',NC_TEST_SIZE='1280x720')
 startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
 run=subprocess.run([str(qa/'NoContent.exe'),'--session','postprocessbaseline','--session-smoke','--session-smoke-frames','2400'],cwd=qa,env=env,startupinfo=startup,timeout=70)
 log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace')
 if run.returncode or '[MOD_ERROR]' in log or '[CYLINDER] ready' not in log or '[SUN_SHAFTS] HDR composite enabled' not in log or '[HDR] linear_rgba16f=1' not in log:raise RuntimeError(log[-4500:])
 files=list(qa.glob('world-gi-metrics.csv'))+list(user.glob('world-gi-metrics.csv'))
 if not files:raise RuntimeError('profiling csv missing')
 with files[0].open(newline='') as f: rows=list(csv.DictReader(f))
 valid=[r for r in rows[1200:] if float(r['frame_ms'])>0 and float(r['frame_gpu_ms'])>0]
 if not valid:raise RuntimeError('profiling samples missing')
 frame=statistics.mean(float(r['frame_ms']) for r in valid);gpu=statistics.mean(float(r['frame_gpu_ms']) for r in valid)
 summary={'backend':backend,'scope':'HDR and sun shafts isolated Cylinder probe; no bloom, not full integration','samples':len(valid),'frame_ms_mean':frame,'fps_from_mean_frame_ms':1000/frame,'gpu_ms_mean':gpu}
 (qa/'baseline.json').write_text(json.dumps(summary,indent=2));print(json.dumps(summary),flush=True)

