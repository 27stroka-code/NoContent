"""Install the supplied archive into a NEW profile; never mutate the input ZIP.

Loader installation is separate: use the official Forge 47.4.28 installer.
No accounts, launcher credentials, original worlds or other profiles are read.
"""
from pathlib import Path, PurePosixPath
import argparse, hashlib, io, json, shutil, tomllib, zipfile

def digest(data): return hashlib.sha256(data).hexdigest()

def metadata(data, name, nested=False, depth=0):
    if depth>8:raise ValueError('Nested JAR depth limit')
    result=[]
    with zipfile.ZipFile(io.BytesIO(data)) as jar:
        for path in ('META-INF/mods.toml','fabric.mod.json'):
            if path not in jar.namelist(): continue
            raw=jar.read(path).decode('utf-8-sig')
            m=tomllib.loads(raw) if path.endswith('toml') else json.loads(raw)
            mods=m.get('mods',[]) if path.endswith('toml') else [{'modId':m['id'],'version':m['version']}]
            for mod in mods:result.append({'id':mod['modId'],'version':mod.get('version',''), 'container':name,'nested':nested,'format':path})
        # Nested dependencies are reported independently; the loader resolves ranges.
        for path in jar.namelist():
            if path.endswith('.jar') and path.startswith('META-INF/'):
                if jar.getinfo(path).file_size>128*1024**2:raise ValueError('Nested JAR size limit')
                result.extend(metadata(jar.read(path),name+'!/'+path,True,depth+1))
    return result

def prepare(archive, profile, kit):
    archive=archive.resolve(strict=True);profile=profile.resolve();kit=kit.resolve(strict=True)
    if profile.exists():raise ValueError('Target profile already exists; choose a new directory.')
    with zipfile.ZipFile(archive) as pack:
        selected=[];excluded=[];seen=set();total=0
        for entry in pack.infolist():
            if entry.is_dir():continue
            leaf=PurePosixPath(entry.filename.replace('\\','/')).name
            if not leaf.endswith('.jar'):continue
            reserved={'con','prn','aux','nul',*(f'com{i}' for i in range(1,10)),*(f'lpt{i}' for i in range(1,10))}
            if not leaf or leaf.casefold() in seen or '..' in leaf or leaf.split('.')[0].casefold() in reserved or any(ord(c)<32 or c in '<>:"|?*' for c in leaf):raise ValueError('Malformed or duplicate archive filename')
            seen.add(leaf.casefold());total+=entry.file_size
            if entry.file_size>256*1024**2 or total>1024**3:raise ValueError('Archive exceeds pack limits')
            data=pack.read(entry)
            item={'file':leaf,'sha256':digest(data),'bytes':len(data),'mods':metadata(data,leaf)}
            if leaf=='cave_dweller-1.20.1-1.1.0.jar':item['reason']='Duplicate mod ID; user selected 1.6.4';excluded.append(item);continue
            selected.append((item,data))
        if not any(i['file']=='cave_dweller-1.20.1-1.6.4.jar' for i,d in selected):raise ValueError('Selected Cave Dweller 1.6.4 missing')
        # Validate all inputs before creating a partially installed profile.
        adapters=[]
        for module in ('client','companion','packcompat'):
            name=f'nocontent-bridge-forge1201-{module}-0.1.0.jar'
            candidates=[kit/module/name,kit/module/'build/libs'/name]
            source=next((p for p in candidates if p.is_file()),None)
            if source is None:raise ValueError('Missing built adapter: '+name)
            adapters.append(source)
        mods=profile/'mods';mods.mkdir(parents=True)
        for item,data in selected:
            target=mods/item['file']
            if target.parent.resolve()!=mods.resolve():raise ValueError('Invalid target')
            target.write_bytes(data)
        for source in adapters:shutil.copy2(source,mods/source.name)
        config=profile/'config';config.mkdir()
        report={'schema':1,'minecraft':'1.20.1','loader':'forge','loaderVersion':'47.4.28','archiveSha256':digest(archive.read_bytes()),'installed':[i for i,d in selected],'excluded':excluded,'bridge':[{'file':p.name,'sha256':digest(p.read_bytes())} for p in adapters]}
        (config/'nocontent-pack-manifest.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
        (profile/'README-NoContent.txt').write_text('Minecraft 1.20.1 / Forge 47.4.28 / Java 17\nThis is an isolated copy of the archive. Cave Dweller 1.6.4 is selected.\nStart with your existing Minecraft launcher. In NoContent, enable minecraft_bridge and press F8.\nNative Ultracraft wings and the NoContent movement controller are mutually exclusive.\n',encoding='utf8')
        return report

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--archive',type=Path,required=True);p.add_argument('--profile',type=Path,required=True);p.add_argument('--kit',type=Path,default=Path(__file__).parent/'forge1201');a=p.parse_args()
    report=prepare(a.archive,a.profile,a.kit);print(f"Prepared {len(report['installed'])} archive JARs + 3 bridge/addon JARs in {a.profile}")
