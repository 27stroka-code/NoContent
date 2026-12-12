"""Small self-contained GLB writer for generated mod-owned world meshes."""
from pathlib import Path
import json,struct,math
import numpy as np

class WorldMesh:
    def __init__(self,materials):self.materials=materials;self.groups={}
    @staticmethod
    def projected_uv(points,normal):
        # Two metres per repeat, using the face's dominant plane. XZ-only UVs
        # collapse vertical faces into one texture row and create long stripes.
        axis=int(np.argmax(np.abs(normal)))
        a,b=(2,1) if axis==0 else (0,2) if axis==1 else (0,1)
        return [(v[a]*.5,v[b]*.5) for v in points]
    def tri(self,material,points,uv=None,normals=None,tint=(1,1,1),alpha=None):
        p=np.asarray(points,dtype=float);n=np.cross(p[1]-p[0],p[2]-p[0]);length=np.linalg.norm(n)
        if length<1e-9:return
        n/=length
        if uv is None:uv=self.projected_uv(p,n)
        color=np.asarray(tint)**2.2;group=self.groups.setdefault(material,[])
        for i in range(3):group.append([*p[i],*(n if normals is None else normals[i]),*uv[i],*color,1 if alpha is None else alpha[i]])
    def quad(self,material,p,uv=None,normals=None,tint=(1,1,1)):
        if uv is None:
            vertices=np.asarray(p,dtype=float)
            uv=self.projected_uv(vertices,np.cross(vertices[1]-vertices[0],vertices[2]-vertices[0]))
        for ids in ((0,1,2),(0,2,3)):
            self.tri(material,[p[i] for i in ids],uv=None if uv is None else [uv[i] for i in ids],normals=None if normals is None else [normals[i] for i in ids],tint=tint)
    def save(self,path,animation=None):
        data=bytearray();views=[];accessors=[];primitives=[];images=[];materials=[]
        def blob(raw,target=None):
            while len(data)%4:data.append(0)
            v=dict(buffer=0,byteOffset=len(data),byteLength=len(raw))
            if target:v['target']=target
            views.append(v);data.extend(raw);return len(views)-1
        def acc(array,shape,kind=5126,target=34962):
            a=np.asarray(array,dtype='<f4' if kind==5126 else '<u4');v=blob(a.tobytes(),target)
            item=dict(bufferView=v,componentType=kind,count=len(a),type=shape)
            if shape in ('SCALAR','VEC3'):item.update(min=np.atleast_1d(a.min(axis=0)).tolist(),max=np.atleast_1d(a.max(axis=0)).tolist())
            accessors.append(item);return len(accessors)-1
        for name,rows in self.groups.items():
            spec=self.materials[name];a,indices=np.unique(np.asarray(rows,dtype='f4'),axis=0,return_inverse=True);index=len(materials)
            images.append(dict(bufferView=blob(spec['texture']),mimeType='image/png'))
            mat=dict(name=name,doubleSided=spec.get('double_sided',False),alphaMode='BLEND' if spec.get('alpha',1)<1 else 'OPAQUE',pbrMetallicRoughness=dict(baseColorTexture=dict(index=index),baseColorFactor=[1,1,1,spec.get('alpha',1)],metallicFactor=0,roughnessFactor=spec.get('roughness',.95)))
            materials.append(mat)
            attrs={key:acc(a[:,lo:hi],shape) for key,lo,hi,shape in [('POSITION',0,3,'VEC3'),('NORMAL',3,6,'VEC3'),('TEXCOORD_0',6,8,'VEC2'),('COLOR_0',8,12,'VEC4')]}
            primitive=dict(attributes=attrs,indices=acc(indices,'SCALAR',5125,34963),material=index,mode=4)
            if animation:
                delta=np.zeros_like(a[:,:3]);delta[:,1]=.025*np.sin(a[:,0]*1.8+a[:,2]*1.1)*a[:,11]
                primitive['targets']=[dict(POSITION=acc(delta,'VEC3'))]
            primitives.append(primitive)
        mesh=dict(primitives=primitives);model=dict(asset=dict(version='2.0',generator='NoContent original world mesh builder'),scene=0,scenes=[dict(nodes=[0])],nodes=[dict(name=Path(path).stem,mesh=0)],meshes=[mesh],bufferViews=views,accessors=accessors,materials=materials,images=images,textures=[dict(sampler=0,source=i) for i in range(len(images))],samplers=[dict(magFilter=9729,minFilter=9987,wrapS=10497,wrapT=10497)])
        if animation:
            mesh['weights']=[0.];times=np.linspace(0,8,97,dtype='f4');weights=np.sin(times*math.tau/8);weights[-1]=weights[0]
            source=acc(times,'SCALAR',target=None);target=acc(weights,'SCALAR',target=None)
            model['animations']=[dict(name=animation,samplers=[dict(input=source,output=target,interpolation='LINEAR')],channels=[dict(sampler=0,target=dict(node=0,path='weights'))])]
        model['buffers']=[dict(byteLength=len(data))]
        decoded=sum(a['count']*{'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']] for a in accessors)
        assert decoded<=2000000 and all(a['count']<=200000 for a in accessors)
        raw=json.dumps(model,separators=(',',':')).encode();raw+=b' '*((-len(raw))%4);data+=b'\0'*((-len(data))%4)
        glb=struct.pack('<III',0x46546c67,2,28+len(raw)+len(data))+struct.pack('<II',len(raw),0x4e4f534a)+raw+struct.pack('<II',len(data),0x004e4942)+data
        assert len(glb)<=16*1024*1024
        Path(path).write_bytes(glb);p=np.concatenate([np.asarray(v)[:,:3] for v in self.groups.values()])
        return dict(triangles=sum(len(v)//3 for v in self.groups.values()),decoded_values=decoded,bytes=len(glb),bounds_min=p.min(axis=0).tolist(),bounds_max=p.max(axis=0).tolist())
