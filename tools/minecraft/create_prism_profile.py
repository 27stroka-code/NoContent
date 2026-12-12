"""Prepare a separate legitimate launcher instance; never reads or writes account secrets."""
import argparse, json, shutil
from pathlib import Path
from prepare_profile import prepare

def create(archive, root, java, userdata, client):
    if not (root/'PrismLauncher/prismlauncher.exe').is_file():raise ValueError('verified_prism_launcher_missing')
    instance=root/'PrismLauncher/instances/winterF-NoContent'
    if instance.exists():raise ValueError('instance_already_exists')
    instance.mkdir(parents=True)
    prepare(archive,Path(__file__).resolve().parents[2]/'docs/minecraft-bridge/pack.lock.json',instance/'.minecraft')
    shutil.copy2(client,instance/'.minecraft/mods'/client.name)
    pack={'formatVersion':1,'components':[
        {'uid':'org.lwjgl3','version':'3.3.3','dependencyOnly':True},
        {'uid':'net.minecraft','version':'1.21.1','important':True},
        {'uid':'net.neoforged','version':'21.1.238','important':True}]}
    (instance/'mmc-pack.json').write_text(json.dumps(pack,indent=2),encoding='utf-8')
    (instance/'instance.cfg').write_text('\n'.join([
        '[General]','InstanceType=OneSix','name=winterF · NoContent','iconKey=default',
        'OverrideJavaLocation=true','JavaPath='+java.as_posix(),
        'OverrideMemory=true','MinMemAlloc=1024','MaxMemAlloc=6144',
        'OverrideWindow=true','MinecraftWinWidth=960','MinecraftWinHeight=540',
        'OverrideJavaArgs=true','JvmArgs=-Dnocontent.endpoint="'+(userdata/'minecraft/endpoint.json').as_posix()+'"',
        'notes=Original winterF: 73 unchanged JARs + NoContent client adapter. Sign in through the launcher.',
        '']),encoding='utf-8')
    config=userdata/'minecraft/launcher.json';config.parent.mkdir(parents=True,exist_ok=True)
    if config.exists():raise ValueError('launcher_configuration_already_exists')
    config.write_text(json.dumps({'schema':1,'program':str(root/'PrismLauncher/prismlauncher.exe'),'arguments':['--dir',str(root/'PrismLauncher'),'--launch','winterF-NoContent']},indent=2),encoding='utf-8')
    print('Created isolated Prism instance and NoContent launcher configuration. Microsoft sign-in remains with the launcher.')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('archive',type=Path);p.add_argument('--root',type=Path,required=True);p.add_argument('--java',type=Path,required=True);p.add_argument('--userdata',type=Path,required=True);p.add_argument('--client',type=Path,required=True);a=p.parse_args();create(a.archive,a.root,a.java,a.userdata,a.client)
