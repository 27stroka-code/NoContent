"""Attach a measured loader inventory without inventing Jar-in-Jar choices."""
import argparse,json
from pathlib import Path

def attach(lock_path, effective_path):
    lock=json.loads(lock_path.read_text(encoding='utf-8'));effective=json.loads(effective_path.read_text(encoding='utf-8'))
    def nested(j):
        for n in j['nested']:yield n;yield from nested(n)
    all_nested=[n for j in lock['original_jars'] for n in nested(j)]
    choices=[]
    for actual in effective['selected_mods']:
        candidates=[]
        for j in all_nested:
            for meta in j['metadata'].values():
                for m in meta.get('mods',[]):
                    if m.get('modId')==actual['id'] and str(m.get('version'))==actual['version']:candidates.append(j)
        if candidates:choices.append({'mod_id':actual['id'],'version':actual['version'],
            'candidate_paths':[j['path'] for j in candidates],'candidate_sha256':sorted(set(j['sha256'] for j in candidates)),
            'evidence':'actual ModList id/version; candidate bytes independently hashed; physical parent origin not assumed'})
    lock['loader_resolution']={'status':'client_tick_after_successful_load','minecraft':effective['minecraft'],'neoforge':effective['neoforge'],
        'effective_mods':effective['selected_mods'],'selected_nested_by_mod_id_and_version':choices,
        'limitations':['Modless modules and unresolved placeholders are not selected merely by archive presence.','Identical nested binaries may have several candidate parent JARs.','Loader success does not prove mod gameplay/network compatibility.']}
    lock_path.write_text(json.dumps(lock,ensure_ascii=False,indent=2),encoding='utf-8')
    print('Attached',len(effective['selected_mods']),'actual mod entries; matched nested IDs',len(choices))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('lock',type=Path);p.add_argument('effective',type=Path);a=p.parse_args();attach(a.lock,a.effective)
