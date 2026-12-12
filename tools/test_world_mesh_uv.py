"""Validate concrete texel density in an actual generated GLB, including risers."""
from pathlib import Path
import argparse,json,struct
import numpy as np

parser=argparse.ArgumentParser();parser.add_argument('path',nargs='?',default=str(Path(__file__).resolve().parents[1]/'mods/cylinder/models/cylinder.glb'));parser.add_argument('--report-only',action='store_true');args=parser.parse_args()
data=Path(args.path).read_bytes();n=struct.unpack_from('<I',data,12)[0];model=json.loads(data[20:20+n]);binary=data[28+n:]
def values(index):
    a=model['accessors'][index];v=model['bufferViews'][a['bufferView']]
    kind={5126:'<f4',5125:'<u4',5123:'<u2'}[a['componentType']];columns={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']]
    return np.frombuffer(binary,dtype=kind,count=a['count']*columns,offset=v.get('byteOffset',0)+a.get('byteOffset',0)).reshape(a['count'],columns)
ratios=[]
for mesh in model['meshes']:
    for primitive in mesh['primitives']:
        if model['materials'][primitive['material']]['name']!='concrete':continue
        index=values(primitive['indices']).ravel().reshape(-1,3);p=values(primitive['attributes']['POSITION'])[index];uv=values(primitive['attributes']['TEXCOORD_0'])[index]
        world=np.linalg.norm(np.cross(p[:,1]-p[:,0],p[:,2]-p[:,0]),axis=1);delta=uv[:,1:]-uv[:,:1]
        texture=np.abs(delta[:,0,0]*delta[:,1,1]-delta[:,0,1]*delta[:,1,0]);ratios.extend((texture[world>1e-8]/world[world>1e-8]).tolist())
ratios=np.asarray(ratios);bad=int(np.count_nonzero(ratios<.15))
print(json.dumps(dict(concrete_triangles=len(ratios),collapsed_or_stretched_triangles=bad,min_uv_area_per_m2=float(ratios.min()),max_uv_area_per_m2=float(ratios.max())),indent=2))
if not args.report_only:assert bad==0,'Concrete has collapsed/stretched texture coordinates'
