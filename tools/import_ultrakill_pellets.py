"""Import previously extracted Shotgun Projectile resources; original game is read-only."""
import json,sys,shutil
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent))
from export_ultrakill_viewmodels import GLB
ROOT=Path(__file__).resolve().parents[1]
SOURCE=Path('C:/NoContent-backups/shotgun-pellets-20261018')
MOD=ROOT/'mods/ultrakill'
texture=MOD/'textures/shotgun-pellet-yellow.png';charge=MOD/'textures/shotgun-pellet-charge.png'
shutil.copy2(SOURCE/'Basic Color - Yellow.png',texture);shutil.copy2(SOURCE/'charge.png',charge)
d=json.loads((SOURCE/'pellet-mesh.json').read_text(encoding='utf-8'))
for boosted in [False,True]:
 g=GLB();mat=g.material(texture)
 vertices=[[-v[0]*.1,v[1]*.1,v[2]*.1] for v in d['vertices']]
 indices=[i for n in range(0,len(d['indices']),3) for i in [d['indices'][n],d['indices'][n+2],d['indices'][n+1]]]
 attrs={'POSITION':g.accessor(vertices),'NORMAL':g.accessor([[-n[0],n[1],n[2]] for n in d['normals']]),'TEXCOORD_0':g.accessor([[uv[0],1-uv[1]] for uv in d['uv']],'VEC2')}
 g.doc['meshes'].append({'name':'Shotgun Projectile / original Sphere','primitives':[{'attributes':attrs,'indices':g.accessor(indices,'SCALAR','<u2'),'material':mat}]})
 g.doc['nodes'].append({'name':'Shotgun Projectile','mesh':0});g.doc['scenes'][0]['nodes']=[0]
 if boosted:
  m=g.material(charge);g.doc['materials'][m]['alphaMode']='BLEND';g.doc['materials'][m]['pbrMetallicRoughness']['baseColorFactor']=[1,.08,.01,.9]
  # Copy the original charge mask onto a cross, so the glow is visible along the flight.
  for axis in [0,1]:
   v=[[-.1,-.1,0],[.1,-.1,0],[.1,.1,0],[-.1,.1,0]] if axis==0 else [[0,-.1,-.1],[0,-.1,.1],[0,.1,.1],[0,.1,-.1]]
   g.doc['meshes'].append({'primitives':[{'attributes':{'POSITION':g.accessor(v),'TEXCOORD_0':g.accessor([[0,1],[1,1],[1,0],[0,0]],'VEC2')},'indices':g.accessor([0,1,2,0,2,3],'SCALAR','<u2'),'material':m}]})
   g.doc['nodes'].append({'name':'ChargeEffect','mesh':len(g.doc['meshes'])-1});g.doc['scenes'][0]['nodes'].append(len(g.doc['nodes'])-1)
 g.save(MOD/'models'/('pellet-boosted.glb' if boosted else 'pellet.glb'))
print('Imported original Sphere mesh, FriendlyBullet texture and charge mask')
