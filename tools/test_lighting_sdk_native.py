"""Isolated native renderer/UI acceptance test; never opens a user's game save."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import zipfile
from build_world_gi import sdat

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--backend',choices=('gl','vk'),default='gl')
    parser.add_argument('--case',choices=('active','forced','missing','abi','driver','legacy','zip','restore'),default='active')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    qa=root.parent/'NoContent-build/lighting-sdk-native'/f'{args.backend}-{args.case}'
    qa.mkdir(parents=True,exist_ok=True)
    (qa/'nocontent.portable').write_text('Isolated Lighting SDK acceptance package\n')
    if not (qa/'assets').exists():
        if os.name=='nt':
            subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
        else:
            (qa/'assets').symlink_to(root/'assets',target_is_directory=True)
    shutil.copyfile(root.parent/f'NoContent-build/{args.backend}/Release/NoContent.exe',qa/'NoContent.exe')
    for name,parent in [('lighting_tools','mods'),('lighting_hdr_v0','examples'),('surface_sdk_v0','examples')]:
        shutil.copytree(root/parent/name,qa/'mods'/name,dirs_exist_ok=True)
    material=qa/'mods/surface_sdk_v0'
    package=material/'shaders/generated/package.json'
    manifest=json.loads(package.read_text())
    if args.case=='missing':
        package.write_text('{"experimental_version":0,"abi":"future.invalid","variants":{}}')
    elif args.case=='abi':
        for item in manifest['variants'].values():item['baseline_fnv64']='0000000000000000'
        package.write_text(json.dumps(manifest))
    elif args.case=='driver':
        if args.backend!='gl':raise ValueError('driver syntax-error fixture is OpenGL only')
        for name,item in manifest['variants'].items():
            if not name.endswith('_glsl410.sdat'):continue
            file=material/item['file'];data=sdat(file.read_bytes())
            data['stages'][1]['source']+='\nthis_is_a_deliberate_driver_compile_error;\n'
            file.write_bytes(sdat(value=data))
    elif args.case=='zip':
        archive=qa/'mods/surface_sdk_v0.zip'
        with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as out:
            for f in sorted(material.rglob('*')):
                if f.is_file():out.write(f,f.relative_to(material).as_posix())
        # Move only this owned QA folder out of the discovered mods root.
        archived=qa/'surface-source'
        if archived.exists():raise ValueError('Use a fresh ZIP QA directory')
        material.rename(archived)
    user=qa/'userdata';session=user/'sessions/lightingqa';session.mkdir(parents=True,exist_ok=True)
    enabled=['surface_sdk_v0','lighting_tools']
    if args.case!='legacy':enabled.append('lighting_hdr_v0')
    record={'version':1,'id':'lightingqa','name':'Lighting SDK QA','world_type':'standard','world_preset':'',
            'room':{'x':16,'y':5,'z':16,'ceiling':True,'sun_preset':1},'mods':enabled,'mod_options':{},
            'autosave_minutes':5,'updated':'2026-10-27 12:00','has_snapshot':False,
            'player':{'position':[0,.95,2.4],'yaw':3.14159265,'pitch':0,'crouched':False},'entities':[],
            'lighting':{'experimental_version':0,'units':'legacy','authority':'lighting_hdr_v0' if args.case!='legacy' else '', 'lights':[]}}
    file=session/'session.json';file.write_text(json.dumps(record))
    device='gpu_rt' if args.backend=='vk' and args.case!='legacy' else 'cpu'
    settings={'version':1,'volume':0,'sensitivity':1,'language':'ru','backend':args.backend,'width':1280,'height':720,'fullscreen':False,'vsync':False,'world_gi':1,'gi_execution':device,'gi_light_rays':16,'gi_smoothing':2,'taa':True}
    (user/'settings.json').write_text(json.dumps(settings))
    env=dict(os.environ,NC_USERDATA=str(user),NC_TEST_SIZE='1280x720',NC_SURFACE_SDK_CHECK='1',NC_LIGHTING_TOOLS_CHECK='1')
    for key in ('NC_HDR_CHECK','NC_SHADER_SDK_FORCE_FALLBACK','NC_SURFACE_SDK_EXPECT_FALLBACK'):
        env.pop(key,None)
    fallback=args.case in ('forced','missing','abi','driver','legacy')
    if fallback:env['NC_SURFACE_SDK_EXPECT_FALLBACK']='1'
    if args.case=='forced':env['NC_SHADER_SDK_FORCE_FALLBACK']='1'
    startup=None
    if os.name=='nt':
        startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
    runs=('seed','restore') if args.case=='restore' else ('seed',)
    for run in runs:
        command=[str(qa/'NoContent.exe'),'--session','lightingqa','--session-smoke','--session-smoke-frames','500','--gi-device',device]
        # OpenGL reads its own framebuffer without desktop capture. Hidden Vulkan
        # QA uses actual GPU resource/scene validation; WGC requires a visible HWND.
        if args.backend=='gl':command+=['--graphics-capture']
        if args.case=='legacy':command+=['--legacy']
        p=subprocess.Popen(command,cwd=qa,env=env,startupinfo=startup)
        try:code=p.wait(timeout=55)
        except subprocess.TimeoutExpired:
            p.kill();p.wait();raise RuntimeError('Owned native SDK QA timed out')
        log=(qa/'nocontent.log').read_text(errors='replace');errors=(qa/'nocontent-errors.log').read_text(errors='replace')
        (qa/f'{run}.log').write_text(log);(qa/f'{run}-errors.log').write_text(errors)
        if code or '[MOD_ERROR]' in log or '[SURFACE_SDK_SMOKE]' not in log or '[LIGHTING_TOOLS_SMOKE]' not in log or '[STOP] world and lua released' not in log:
            raise RuntimeError(f'Native SDK {args.backend}/{args.case}/{run} failed:\n{errors[-3000:]}\n{log[-5000:]}')
        if args.backend=='vk' and args.case!='legacy' and 'mode=gpu-rt' not in log:
            raise RuntimeError('Native RT unexpectedly fell back')
        saved=json.loads(file.read_text());lamps=[x for x in saved['lighting']['lights'] if x['owner']=='lighting_tools']
        expected=1 if run=='seed' else 2
        if len(lamps)!=expected or not any(x['intensity']==187 for x in lamps):raise RuntimeError('Native tool lamp did not persist')
        if len(saved['entities'])!=1:raise RuntimeError('SDK sample duplicated across restart')
        if args.backend=='gl':
            if not (qa/'room-preview.png').is_file():raise RuntimeError('Native screenshot absent')
            shutil.copyfile(qa/'room-preview.png',qa/f'{run}.png')
        print(f'Native SDK {args.backend}/{args.case}/{run}: actual hook/fallback, Q editor, PBR/GI and saved lamps PASS')

if __name__=='__main__':main()
