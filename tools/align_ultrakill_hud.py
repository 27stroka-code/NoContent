"""Lay out the ULTRAKILL HUD on a shared, level grid."""
import json, shutil
from pathlib import Path
from PIL import Image
root=Path(__file__).resolve().parents[1]
mod=root/'mods/ultrakill'
backup=Path('C:/NoContent-backups/ultrakill-hud-aligned-20261017')
files=['ui/hud.json','textures/hud/weapon-panel.svg','textures/hud/bar.svg',
       *['textures/hud/stamina-'+str(i)+'.svg' for i in range(3)]]
for rel in files:
    target=backup/rel
    target.parent.mkdir(parents=True,exist_ok=True)
    if not target.exists():shutil.copyfile(mod/rel,target)
rows=json.loads((mod/'ui/hud.json').read_text(encoding='utf-8-sig'))
for row in rows:
    name=row['id']
    if name=='weapon_panel':row.update(x=14,y=-14,width=300,height=180)
    if name in ('revolver','shotgun','railgun'):
        size=Image.open(mod/row['texture']).size
        height=round(230*size[1]/size[0])
        row.update(x=26,y=-132+height//2,width=230,height=height)
    if name in ('charge_icon','rail_charge'):row.update(x=276,y=-93,width=34,height=78)
    if name=='feedbacker':row.update(x=280,y=-28,width=26,height=24)
    if name in ('health','health_track'):row.update(x=22,y=-42,width=238,height=18)
    if name=='hp':row.update(x=29,y=-42,font_size=16,rotation=0)
    for i in range(3):
        if name in ('stamina'+str(i),'stamina_track'+str(i)):
            row.update(x=22+i*80,y=-22,width=78,height=14)
(mod/'ui/hud.json').write_text(json.dumps(rows,indent=2)+'\n',encoding='utf-8')
def svg(name,w,h,body):
    (mod/'textures/hud'/name).write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">{body}</svg>\n',encoding='utf-8')
svg('weapon-panel.svg',300,180,
    '<g fill="#17191c" fill-opacity=".64" stroke="#818389" stroke-opacity=".12" stroke-width="1">'
    '<path d="M6 0 H248 L254 6 V118 L248 124 H6 L0 118 V6 Z"/>'
    '<path d="M264 0 H294 L300 6 V118 L294 124 H264 L258 118 V6 Z"/>'
    '<path d="M6 128 H248 L254 134 V174 L248 180 H6 L0 174 V134 Z"/>'
    '<path d="M264 128 H294 L300 134 V174 L294 180 H264 L258 174 V134 Z"/></g>')
svg('bar.svg',238,18,'<path d="M4 0 H234 L238 4 V14 L234 18 H4 L0 14 V4 Z" fill="white"/>')
for i in range(3):
    svg('stamina-'+str(i)+'.svg',78,14,'<path d="M3 0 H75 L78 3 V11 L75 14 H3 L0 11 V3 Z" fill="white"/>')
print('Aligned weapon, charge, arm, health and stamina panels.')
