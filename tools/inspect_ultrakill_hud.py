"""Read-only inventory of the installed game's UI sprites; never writes to Steam."""
import sys, pathlib, json
sys.path.insert(0, 'C:/NoContent-tools/ultrakill-inspect/python')
import UnityPy
root = pathlib.Path('C:/Program Files (x86)/Steam/steamapps/common/ULTRAKILL/ULTRAKILL_Data/StreamingAssets/aa/StandaloneWindows64')
out = pathlib.Path('C:/NoContent-backups/ultrakill-hud-originals-20261017')
out.mkdir(exist_ok=True)
env = UnityPy.load(str(root/'assets_assets_assets/textures.bundle'))
rows=[]
for obj in env.objects:
    if obj.type.name != 'Sprite': continue
    name=obj.peek_name() or ''
    if any(word in name.lower() for word in ['fist','feedback','revolver','shotgun','rail','hud','lightning','arm','panel']):
        row={'name':name,'path_id':obj.path_id,'cab':obj.assets_file.name}
        try:
            sprite=obj.read(); path=out/(str(obj.path_id)+'.png');sprite.image.save(path)
            row['file']=path.name
        except Exception as ex: row['error']=str(ex)
        rows.append(row)
(out/'sprites.json').write_text(json.dumps(rows,indent=2),encoding='utf-8')
print(json.dumps(rows,indent=2))
