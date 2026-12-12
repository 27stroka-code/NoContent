"""Materialize a fresh local profile from the user's archive, never patch original JARs."""
import argparse, hashlib, json, zipfile
from pathlib import Path, PurePosixPath

def prepare(archive, lock_path, output):
    lock=json.loads(lock_path.read_text(encoding='utf-8'))
    with archive.open('rb') as stream:
        if hashlib.file_digest(stream,'sha256').hexdigest()!=lock['archive']['sha256']: raise ValueError('archive_hash_mismatch')
    if output.exists() and any(output.iterdir()): raise ValueError('target_must_be_new_or_empty')
    output.mkdir(parents=True,exist_ok=True);mods=output/'mods';mods.mkdir(exist_ok=True)
    with zipfile.ZipFile(archive) as z:
        for jar in lock['original_jars']:
            name=jar['path'];path=PurePosixPath(name)
            if len(path.parts)!=1 or path.is_absolute() or ':' in name or '\\' in name:raise ValueError('unexpected_mod_path')
            data=z.read(name)
            if hashlib.sha256(data).hexdigest()!=jar['sha256']:raise ValueError('jar_hash_mismatch')
            (mods/name).write_bytes(data)
    (output/'nocontent-profile.json').write_text(json.dumps({'schema':1,'minecraft':'1.21.1','neoforge':lock['chosen_neoforge'],'originalArchiveSha256':lock['archive']['sha256'],'jars':len(lock['original_jars']),'loaderStatus':'not_run','fixes':[]},indent=2),encoding='utf-8')
    print(f'Created {len(lock["original_jars"])} unchanged JARs in {output}')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('archive',type=Path);p.add_argument('output',type=Path);p.add_argument('--lock',type=Path,default=Path(__file__).resolve().parents[2]/'docs/minecraft-bridge/pack.lock.json');a=p.parse_args();prepare(a.archive,a.lock,a.output)
