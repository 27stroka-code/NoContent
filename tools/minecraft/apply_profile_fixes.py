"""Only config changes justified by an actual winterF load; never edits a JAR."""
import argparse, hashlib, json
from pathlib import Path

def apply(profile):
    file=profile/'config/entityculling.json';file.parent.mkdir(parents=True,exist_ok=True)
    old=file.read_bytes() if file.exists() else None
    data=json.loads(old) if old else {'configVersion':9}
    wanted=['mts:builder_existing','mts:builder_rendering','mts:builder_seat']
    for key in ('entityWhitelist','tickCullingWhitelist'):
        data[key]=list(dict.fromkeys(data.get(key,[])+wanted))
    if old and not file.with_suffix('.json.before-nocontent').exists():file.with_suffix('.json.before-nocontent').write_bytes(old)
    file.write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf-8')
    record={'kind':'client_config','file':'config/entityculling.json','change':'whitelist MTS vehicle/seat entities for rendering and ticking',
            'evidence':'Actual MTS diagnostic: ENTITY CULLING MOD ... CULLS ALL IV VEHICLES UNLESS these three IDs are whitelisted',
            'before_sha256':hashlib.sha256(old).hexdigest() if old else None,'after_sha256':hashlib.sha256(file.read_bytes()).hexdigest()}
    (profile/'nocontent-profile-fixes.json').write_text(json.dumps([record],indent=2),encoding='utf-8')
    print('Applied documented MTS/EntityCulling whitelist. Original JARs unchanged.')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('profile',type=Path);apply(p.parse_args().profile)
