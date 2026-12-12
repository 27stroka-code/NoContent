"""Convert extracted Unity sprite alpha masks into tintable NoContent textures.

The read-only source exports are retained separately. RGB is normalized because
the original UI material colors black sprite masks; NoContent multiplies RGB.
No shapes are drawn or approximated here.
"""
from pathlib import Path
import json, hashlib, shutil
from PIL import Image

ROOT=Path(__file__).resolve().parents[1]
SOURCE=Path('C:/NoContent-backups/ultrakill-hud-originals-20261017')
DEST=ROOT/'mods/ultrakill/textures/hud'
backup=SOURCE/'before-import'
backup.mkdir(exist_ok=True)
layout_path=ROOT/'mods/ultrakill/ui/hud.json'
if not (backup/'hud.json').exists(): shutil.copyfile(layout_path,backup/'hud.json')
assets={
 'revolver-original':-3175722120574009641,
 'shotgun-original':-6659492476333151974,
 'railgun-original':575384892335243679,
 'charge-original':8058923066403604433,
 'feedbacker-original':-9014061619156616854,
}
inventory={r['path_id']:r for r in json.loads((SOURCE/'sprites.json').read_text())}
provenance=[]
for name,pid in assets.items():
    source=SOURCE/(str(pid)+'.png')
    im=Image.open(source).convert('RGBA')
    # Preserve the original silhouette and antialiasing exactly.
    converted=Image.new('RGBA',im.size,'white'); converted.putalpha(im.getchannel('A'))
    converted.save(DEST/(name+'.png'))
    provenance.append(dict(inventory[pid],output=name+'.png',source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),conversion='white RGB; unchanged original alpha'))
layout=json.loads(layout_path.read_text(encoding='utf-8-sig'))
for row in layout:
    name=row['id']
    key={'revolver':'revolver-original','shotgun':'shotgun-original','railgun':'railgun-original',
         'charge_icon':'charge-original','rail_charge':'charge-original','feedbacker':'feedbacker-original'}.get(name)
    if key:row['texture']='textures/hud/'+key+'.png'
    if name in ('revolver','shotgun','railgun'):
        # Keep the source sprite proportions instead of stretching every gun
        # into the same rectangle. Center each inside the existing gun panel.
        size=Image.open(DEST/(key+'.png')).size
        width=220 if name=='revolver' else 239
        height=round(width*size[1]/size[0])
        row.update(width=width,height=height,x=24+(239-width)//2,y=-141+height//2)
    if name=='feedbacker':row.update(x=281,y=-65,width=27,height=24)
layout_path.write_text(json.dumps(layout,indent=2)+'\n',encoding='utf-8')
(ROOT/'docs/ultrakill/hud-original-sprites.json').write_text(json.dumps(provenance,indent=2)+'\n',encoding='utf-8')
print('Imported',len(assets),'original sprites; original alpha masks preserved.')
