"""Add stable breech emitters to the original animated shotgun, without changing clips."""
import json,struct
from pathlib import Path
import numpy as np

def add_nodes(path):
 path=Path(path);raw=path.read_bytes();n=struct.unpack_from('<I',raw,12)[0];doc=json.loads(raw[20:20+n]);nodes=doc['nodes']
 if any(x.get('name')=='BreechSmokeL' for x in nodes):return
 parent={c:i for i,x in enumerate(nodes) for c in x.get('children',[])}
 def world(i):
  nd=nodes[i];x,y,z,w=nd.get('rotation',[0,0,0,1]);q=np.array([x,y,z,w]);x,y,z,w=q/np.linalg.norm(q)
  m=np.eye(4);m[:3,:3]=np.array([[1-2*y*y-2*z*z,2*x*y-2*z*w,2*x*z+2*y*w],[2*x*y+2*z*w,1-2*x*x-2*z*z,2*y*z-2*x*w],[2*x*z-2*y*w,2*y*z+2*x*w,1-2*x*x-2*y*y]])@np.diag(nd.get('scale',[1,1,1]));m[:3,3]=nd.get('translation',[0,0,0]);return world(parent[i])@m if i in parent else m
 barrel=next(i for i,x in enumerate(nodes) if x.get('name')=='FrontBone');inverse=np.linalg.inv(world(barrel))
 for side in ['L','R']:
  shell=next(i for i,x in enumerate(nodes) if x.get('name')=='Shell '+side);point=inverse@world(shell)@np.array([0,0,0,1])
  nodes[barrel].setdefault('children',[]).append(len(nodes));nodes.append({'name':'BreechSmoke'+side,'translation':(point[:3]+np.array([0.22883989121183113, -0.4950246769114612, 0.1121585640638951])).tolist()})
 data=json.dumps(doc,separators=(',',':')).encode();data+=b' '*((-len(data))%4);tail=raw[20+n:];path.write_bytes(struct.pack('<III',0x46546c67,2,20+len(data)+len(tail))+struct.pack('<II',len(data),0x4e4f534a)+data+tail)
if __name__=='__main__':add_nodes(Path(__file__).resolve().parents[1]/'mods/ultrakill/models/shotgun.glb')
