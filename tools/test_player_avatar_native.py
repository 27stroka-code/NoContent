"""Native avatar acceptance and screenshots in an isolated portable package."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--backend',choices=('gl','vk'),default='gl')
    parser.add_argument('--pose',choices=('idle','walk','sprint','down','crouch','crouch_down','down90','up90','crouch_down90','fall','fall_half','fall_down'),default='idle')
    parser.add_argument('--indoors',action='store_true')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    qa=root.parent/'NoContent-build/player-avatar-native'/(f'{args.backend}-{args.pose}'+('-indoors' if args.indoors else ''))
    qa.mkdir(parents=True,exist_ok=True)
    (qa/'nocontent.portable').write_text('Isolated NoContent player avatar QA\n')
    if not (qa/'assets').exists():
        if os.name=='nt':
            subprocess.run(['cmd','/c','mklink','/J',str(qa/'assets'),str(root/'assets')],check=True,capture_output=True)
        else:(qa/'assets').symlink_to(root/'assets',target_is_directory=True)
    shutil.copyfile(root.parent/f'NoContent-build/{args.backend}/Release/NoContent.exe',qa/'NoContent.exe')
    shutil.copytree(root/'mods/playground',qa/'mods/playground',dirs_exist_ok=True)
    user=qa/'userdata'; session=user/'sessions/avatarqa'
    session.mkdir(parents=True,exist_ok=True)
    record={'version':1,'id':'avatarqa','name':'Player avatar QA','world_type':'standard','world_preset':'',
            'room':{'x':16,'y':5,'z':16,'ceiling':args.indoors,'sun_preset':1},'mods':['playground'],'mod_options':{},
            'autosave_minutes':5,'updated':'2026-10-27 15:00','has_snapshot':False,
            'player':{'position':[0,.95,0],'yaw':3.14159265,'pitch':0,'crouched':False},'entities':[]}
    (session/'session.json').write_text(json.dumps(record))
    settings={'version':1,'volume':0,'sensitivity':1,'language':'ru','backend':args.backend,
              'width':1280,'height':720,'fullscreen':False,'vsync':False,'world_gi':0,'taa':False}
    (user/'settings.json').write_text(json.dumps(settings))
    env=dict(os.environ,NC_USERDATA=str(user),NC_TEST_SIZE='1280x720',
             NC_PLAYER_AVATAR_CHECK='1',NC_PLAYER_AVATAR_POSE=args.pose)
    command=[str(qa/'NoContent.exe'),'--session','avatarqa','--session-smoke','--session-smoke-frames','140']
    if args.backend=='gl':command+=['--graphics-capture']
    startup=None
    if os.name=='nt':
        startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
    process=subprocess.Popen(command,cwd=qa,env=env,startupinfo=startup)
    try:status=process.wait(timeout=55)
    except subprocess.TimeoutExpired:
        process.kill();process.wait();raise RuntimeError('Owned avatar QA process timed out')
    log=(qa/'nocontent.log').read_text(encoding='utf-8',errors='replace')
    error=(qa/'nocontent-errors.log').read_text(encoding='utf-8',errors='replace')
    (qa/'result.log').write_text(log,encoding='utf-8')
    if status or '[PLAYER_AVATAR]' not in log or '[HEAD_ORBIT]' not in log or '[AVATAR_FALL]' not in log or '[ERROR]' in error or 'missing_shader' in log:
        raise RuntimeError(f'Avatar QA failed {status}\n{log[-6000:]}\n{error[-3000:]}')
    if args.backend=='gl':
        shutil.copyfile(qa/'room-preview.png',qa/'avatar.png')
    print(f'{args.backend}/{args.pose}: native rigid geometry, camera, crouch ground contact, swing and renderer PASS')
    print(qa)

if __name__=='__main__':main()
