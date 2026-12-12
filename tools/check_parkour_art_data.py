"""Validate actual GLB buffers, route preservation and installed SDK compatibility."""
from pathlib import Path
import argparse,json,struct
import numpy as np
from shader_sdk import fingerprint
root=Path(__file__).resolve().parents[1];mod=root/'mods/parkour'
p=argparse.ArgumentParser();p.add_argument('--previous',type=Path);p.add_argument('--installed',type=Path);a=p.parse_args()
route=json.loads((mod/'data/route.json').read_text())
if a.previous:
    old=json.loads((a.previous/'data/route.json').read_text())
    assert route['nodes']==old['nodes'] and route['finish']==old['finish'],'Playable route changed'
triangles=0;vertices=0
for path in (mod/'models').glob('*.glb'):
    raw=path.read_bytes();n=struct.unpack_from('<I',raw,12)[0];doc=json.loads(raw[20:20+n]);binary=raw[28+n:]
    def accessor(index):
        d=doc['accessors'][index];v=doc['bufferViews'][d['bufferView']]
        channels={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[d['type']]
        return np.frombuffer(binary,dtype='<f4'if d['componentType']==5126 else '<u4',count=d['count']*channels,offset=v.get('byteOffset',0)+d.get('byteOffset',0)).reshape(-1,channels)
    for mesh in doc['meshes']:
        for primitive in mesh['primitives']:
            ns=accessor(primitive['attributes']['NORMAL']);ps=accessor(primitive['attributes']['POSITION'])
            assert np.isfinite(ps).all() and np.isfinite(ns).all(),path
            assert np.max(np.abs(np.linalg.norm(ns,axis=1)-1))<1e-4,path
            ids=accessor(primitive['indices']);assert ids.max()<len(ps),path
            triangles+=len(ids)//3;vertices+=len(ps)
package=json.loads((mod/'shaders/generated/package.json').read_text())
for name,entry in package['variants'].items():
    assert (mod/entry['file']).is_file()
    assert fingerprint((root/'assets/shaders'/name).read_bytes())==entry['baseline_fnv64']
    if a.installed:assert (a.installed/'assets/shaders'/name).read_bytes()==(root/'assets/shaders'/name).read_bytes(),name
report=dict(models=len(list((mod/'models').glob('*.glb'))),triangles=triangles,vertices=vertices,route_unchanged=bool(a.previous),shader_variants=len(package['variants']),model_bytes=sum(x.stat().st_size for x in (mod/'models').glob('*.glb')))
out=root/'docs/evidence/parkour-art';out.mkdir(parents=True,exist_ok=True);(out/'data-validation.json').write_text(json.dumps(report,indent=2));print(report)
