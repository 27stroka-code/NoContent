"""Exercise the actual Lua mods, native input and Jolt in an isolated session."""
import argparse,json,os,shutil,subprocess
from pathlib import Path

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--backend',choices=('gl','vk'),default='gl')
    parser.add_argument('--zip-mods',action='store_true')
    args=parser.parse_args();root=Path(__file__).resolve().parents[1]
    qa=root.parent/'NoContent-build/camera-animation-native'/(args.backend+('-zip' if args.zip_mods else ''))
    qa.mkdir(parents=True,exist_ok=True)
    (qa/'nocontent.portable').write_text('Isolated camera/animation QA\n')
    if not (qa/'assets').exists():
        if os.name=='nt':subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
        else:(qa/'assets').symlink_to(root/'assets',target_is_directory=True)
    shutil.copyfile(root.parent/f'NoContent-build/{args.backend}/Release/NoContent.exe',qa/'NoContent.exe')
    for name in ('you_are_a_camera','player_animations','playground'):
        if args.zip_mods and name!='playground':
            (qa/'mods').mkdir(parents=True,exist_ok=True)
            shutil.copyfile(root/'dist/mods'/(name+'-0.1.0.zip'),qa/'mods'/(name+'.zip'))
        else:shutil.copytree(root/'mods'/name,qa/'mods'/name,dirs_exist_ok=True)
    user=qa/'userdata';session=user/'sessions/cameraqa';session.mkdir(parents=True,exist_ok=True)
    record={'version':1,'id':'cameraqa','name':'Camera and hello QA','world_type':'standard','world_preset':'',
      'room':{'x':16,'y':5,'z':16,'ceiling':False,'sun_preset':1},
      'mods':['you_are_a_camera','player_animations','playground'],'mod_options':{},'autosave_minutes':5,
      'updated':'2026-10-27 21:00','has_snapshot':False,'player':{'position':[0,.95,2.4],'yaw':3.14159265,'pitch':0,'crouched':False},'entities':[]}
    (session/'session.json').write_text(json.dumps(record))
    (user/'settings.json').write_text(json.dumps({'version':1,'volume':0,'sensitivity':1,'backend':args.backend,'language':'ru',
      'width':1280,'height':720,'fullscreen':False,'vsync':False,'world_gi':0,'taa':False}))
    env=dict(os.environ,NC_USERDATA=str(user),NC_TEST_SIZE='1280x720',NC_CAMERA_ANIMATION_CHECK='1')
    env.pop('NC_PLAYER_AVATAR_CHECK',None);env.pop('NC_PLAYER_AVATAR_POSE',None)
    command=[str(qa/'NoContent.exe'),'--session','cameraqa','--session-smoke','--session-smoke-frames','140']
    if args.backend=='gl':command+=['--graphics-capture']
    startup=None
    if os.name=='nt':startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
    p=subprocess.Popen(command,cwd=qa,env=env,startupinfo=startup)
    try:status=p.wait(timeout=55)
    except subprocess.TimeoutExpired:p.kill();p.wait();raise RuntimeError('Owned QA process timed out')
    log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace')
    errors=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace')
    (qa/'result.log').write_text(log,encoding='utf-8')
    if status or log.count('[CAMERA_MODS]')!=2 or '[ERROR]' in errors:
        raise RuntimeError(f'Native camera/animation QA failed {status}\n{log[-7000:]}\n{errors[-3000:]}')
    if args.backend=='gl':shutil.copyfile(qa/'room-preview.png',qa/'camera-wave.png')
    print(f'{args.backend}: real Lua C/F/M/G, free camera, physical body movement, fixed view, gesture and unload PASS')
    print(qa)
if __name__=='__main__':main()
