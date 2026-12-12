"""Real renderer/Jolt Materials Lib acceptance; isolated saves, optional ZIP mod."""
import argparse,json,os,shutil,struct,subprocess,zipfile,zlib
from pathlib import Path

def png(path,normal=False):
    def chunk(kind,data):return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
    rows=[]
    for y in range(8):
        row=bytearray([0])
        for x in range(8):row.extend((128,128,255) if normal else ((240,240,240) if (x//2+y//2)%2 else (165,165,165)))
        rows.append(row)
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',8,8,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(b''.join(rows)))+chunk(b'IEND',b''))

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--backend',choices=('gl','vk'),default='gl');p.add_argument('--zip',action='store_true');p.add_argument('--sdk',action='store_true');args=p.parse_args()
    root=Path(__file__).resolve().parents[1];case=args.backend+('-zip' if args.zip else '')+('-sdk' if args.sdk else '')
    qa=root.parent/'NoContent-build/materials-native'/case;qa.mkdir(parents=True,exist_ok=True)
    (qa/'nocontent.portable').write_text('Isolated Materials Lib QA\n')
    if not (qa/'assets').exists():
        if os.name=='nt':subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
        else:(qa/'assets').symlink_to(root/'assets',target_is_directory=True)
    shutil.copyfile(root.parent/f'NoContent-build/{args.backend}/Release/NoContent.exe',qa/'NoContent.exe')
    source=root/'examples/materials_lib_v0'
    target=qa/('source' if args.zip else 'mods')/'materials_lib_v0';shutil.copytree(source,target,dirs_exist_ok=True)
    if args.sdk:
        shutil.copytree(root/'examples/surface_sdk_v0/shaders',target/'shaders',dirs_exist_ok=True)
        shutil.copytree(root/'examples/surface_sdk_v0/materials',target/'materials',dirs_exist_ok=True)
        script=target/'client/main.lua';text=script.read_text().replace('roughness=.72,','roughness=.72, surface_resource="materials/sample.json",')
        # Exercise the existing colour SDK variant family separately from normal maps.
        text=text.replace('base_color_texture="textures/checker.png", normal_map="textures/normal.png"','base_color_texture="", normal_map=""')
        script.write_text(text)
    if args.zip:
        (qa/'mods').mkdir(exist_ok=True)
        with zipfile.ZipFile(qa/'mods/materials_lib_v0.zip','w',zipfile.ZIP_DEFLATED) as z:
            for f in sorted(target.rglob('*')):
                if f.is_file():z.write(f,f.relative_to(target).as_posix())
    user=qa/'userdata';session=user/'sessions/materialsqa';session.mkdir(parents=True,exist_ok=True)
    record={'version':1,'id':'materialsqa','name':'Materials Lib QA','world_type':'standard','world_preset':'',
      'room':{'x':16,'y':5,'z':16,'ceiling':True,'sun_preset':1},'mods':['materials_lib_v0'],'mod_options':{},'autosave_minutes':5,
      'updated':'2026-10-28 12:00','has_snapshot':False,'player':{'position':[0,.95,3.4],'yaw':3.14159265,'pitch':-.12,'crouched':False},'entities':[]}
    (session/'session.json').write_text(json.dumps(record))
    (user/'settings.json').write_text(json.dumps({'version':1,'volume':0,'sensitivity':1,'backend':args.backend,'language':'ru',
      'width':1280,'height':720,'fullscreen':False,'vsync':False,'world_gi':1,'gi_execution':'cpu','gi_light_rays':16,'taa':False}))
    env=dict(os.environ,NC_USERDATA=str(user),NC_TEST_SIZE='1280x720',NC_MATERIALS_CHECK='1')
    if args.sdk:env['NC_MATERIALS_SDK_CHECK']='1'
    command=[str(qa/'NoContent.exe'),'--session','materialsqa','--session-smoke','--session-smoke-frames','120']
    if args.backend=='gl':command+=['--graphics-capture']
    startup=None
    if os.name=='nt':startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
    process=subprocess.Popen(command,cwd=qa,env=env,startupinfo=startup)
    try:status=process.wait(timeout=70)
    except subprocess.TimeoutExpired:process.kill();process.wait();raise RuntimeError('Owned Materials QA process timed out')
    log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace');errors=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace')
    (qa/'result.log').write_text(log,encoding='utf-8')
    if status or log.count('[MATERIALS_NATIVE]')!=2 or '[ERROR]' in errors:raise RuntimeError(f'{case}: {status}\n{log[-7500:]}\n{errors[-2500:]}')
    if args.backend=='gl':shutil.copyfile(qa/'room-preview.png',qa/'materials.png')
    print(f'{case}: Materials Lib real Lua, Jolt, GPU, GI, hot updates and fallback PASS\n{qa}')

if __name__=='__main__':main()
