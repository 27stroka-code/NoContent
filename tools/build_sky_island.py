"""Original, deterministic Skybox map assets. Metres, Y up; no external assets."""
from pathlib import Path
import io,json,math,random,struct
import numpy as np
from PIL import Image,ImageFilter

ROOT=Path(__file__).resolve().parents[1]/'mods/skybox'
R=random.Random(371924)
WIND_STRENGTH=2.0
for name in ('models','textures','server','client'):(ROOT/name).mkdir(parents=True,exist_ok=True)

def texture(name,base,grain):
    if name in ('grass','blade'):
        # Match the meadow in direct light under the island's own lighting.
        source=ROOT.parent/'rolling_meadow'/'textures'/f'{name}.png'
        offsets=(-26,-18,-68) if name=='grass' else (-2,27,-64)
        with Image.open(source) as image:
            table=[max(0,min(255,value+offset)) for offset in offsets for value in range(256)]
            image.convert('RGB').point(table).save(ROOT/f'textures/{name}.png')
        return (ROOT/'textures'/f'{name}.png').read_bytes()
    if name=='bark':
        # Keep the selected original image as a reproducible source asset;
        # regeneration must not restore the old sinusoidal stripe texture.
        data=(ROOT/'textures/bark-painted.png').read_bytes()
        (ROOT/'textures/bark.png').write_bytes(data)
        return data
    rng=np.random.default_rng(371924+len(name))
    small=Image.fromarray(rng.integers(30,225,(32,32),dtype='u1')).resize((512,512),Image.Resampling.BICUBIC)
    noise=(np.asarray(small,dtype=float)-128)/128
    yy,xx=np.mgrid[:512,:512]
    if name=='rock': noise+=.23*np.sin(yy*.16+np.sin(xx*.035)*3)+.14*np.sin(xx*.3+yy*.12)
    if name=='leaves': noise+=.40*np.exp(-((xx-256)/7)**2)+.15*np.cos((yy-np.abs(xx-256)*.7)*.17)
    rgb=np.clip(np.array(base)[None,None,:]+noise[...,None]*grain+rng.normal(0,1.8,(512,512,1)),0,255).astype('u1')
    image=Image.fromarray(rgb);image.save(ROOT/f'textures/{name}.png')
    stream=io.BytesIO();image.save(stream,format='PNG');return stream.getvalue()

TEXTURES={name:texture(name,base,grain) for name,base,grain in (
    ('grass',None,None),('blade',None,None),('soil',(101,83,64),22),('rock',(117,119,115),25),
    ('bark',(101,91,77),24),('leaves',(86,113,62),8))}

class Mesh:
    def __init__(self):self.groups={}
    def tri(self,material,points,uv=None,tint=(1,1,1),normals=None):
        p=np.asarray(points,dtype=float);n=np.cross(p[1]-p[0],p[2]-p[0]);length=np.linalg.norm(n)
        if length<1e-8:return
        n/=length;g=self.groups.setdefault(material,[])
        if uv is None:uv=[(v[0]*.55,v[1]*.55+v[2]*.35) for v in p]
        color=np.clip(np.asarray(tint)**2.2,0,1)
        for i,(v,t) in enumerate(zip(p,uv)):g.append([*v,*(n if normals is None else normals[i]),*t,*color,1.])
    def quad(self,material,a,b,c,d,tint=(1,1,1)):
        self.tri(material,[a,b,c],tint=tint);self.tri(material,[a,c,d],tint=tint)
    def save(self,name):
        data=bytearray();views=[];accessors=[];images=[];materials=[];meshes=[]
        nodes=[{'name':name,'children':[]}];channels=[];samplers=[]
        def blob(raw,target=None):
            while len(data)%4:data.append(0)
            view={'buffer':0,'byteOffset':len(data),'byteLength':len(raw)}
            if target:view['target']=target
            views.append(view);data.extend(raw);return len(views)-1
        def accessor(array,shape,kind=5126,target=34962):
            a=np.asarray(array,dtype='<f4' if kind==5126 else '<u4');v=blob(a.tobytes(),target)
            item={'bufferView':v,'componentType':kind,'count':len(a),'type':shape}
            if shape in ('SCALAR','VEC3'):
                item.update(min=np.atleast_1d(a.min(axis=0)).tolist(),max=np.atleast_1d(a.max(axis=0)).tolist())
            accessors.append(item);return len(accessors)-1
        for material,vertices in self.groups.items():
            a=np.asarray(vertices,dtype='f4');idx=len(materials)
            images.append({'bufferView':blob(TEXTURES[material]),'mimeType':'image/png'})
            materials.append({'name':material,'doubleSided':material in ('blade','leaves'),'pbrMetallicRoughness':{'baseColorTexture':{'index':idx},'metallicFactor':0,'roughnessFactor':.95}})
            moving=material in ('blade','leaves')
            # Four phase groups add only three draws per foliage material.
            # Partition whole triangles; never split a blade/leaf along a seam.
            faces=a.reshape(-1,3,12)
            per_plant=3 if material=='blade' else 2 if material=='leaves' else 1
            centers=np.repeat(faces.reshape(-1,per_plant,3,12)[:,:,:,:3].mean(axis=(1,2)),per_plant,axis=0)
            groups=np.floor((centers[:,0]+centers[:,2])*.06).astype(int)%4
            for group in range(4 if moving else 1):
                rows=faces[groups==group].reshape(-1,12) if moving else a
                if not len(rows):continue
                vertices,indices=np.unique(rows,axis=0,return_inverse=True)
                attrs={key:accessor(vertices[:,lo:hi],shape) for key,lo,hi,shape in [('POSITION',0,3,'VEC3'),('NORMAL',3,6,'VEC3'),('TEXCOORD_0',6,8,'VEC2'),('COLOR_0',8,12,'VEC4')]}
                primitive={'attributes':attrs,'indices':accessor(indices,'SCALAR',5125,34963),'material':idx,'mode':4}
                mesh={'primitives':[primitive]}
                node=len(nodes);nodes[0]['children'].append(node)
                nodes.append({'name':material+str(group),'mesh':len(meshes)})
                if moving:
                    pos=vertices[:,:3];delta=np.zeros_like(pos)
                    if material=='blade':
                        # UV height pins every root and gives soft quadratic bending.
                        strength=vertices[:,7]**2
                        local=.85+.15*np.sin(pos[:,0]*1.8+pos[:,2]*1.3)
                        delta[:,0]=.035*strength*local;delta[:,2]=.018*strength*local
                    else:
                        # Gentle local flutter; only foliage receives these deltas.
                        local=.7+.3*np.sin(pos[:,0]*1.7+pos[:,2]*1.3+pos[:,1]*.8)
                        delta[:,0]=.065*local;delta[:,1]=.014*np.sin(pos[:,2]*2.2)*local
                        delta[:,2]=.035*local
                    delta*=WIND_STRENGTH
                    primitive['targets']=[{'POSITION':accessor(delta,'VEC3')}]
                    mesh['weights']=[0.]
                    times=np.linspace(0,8,97,dtype='f4');phase=group*1.1
                    weights=.78*np.sin(times*math.tau/8+phase)+.22*np.sin(times*math.tau/4+phase*.7)
                    # Start/end agree exactly, avoiding a pop at the loop seam.
                    weights[-1]=weights[0]
                    samplers.append({'input':accessor(times,'SCALAR',target=None),'output':accessor(weights,'SCALAR',target=None),'interpolation':'LINEAR'})
                    channels.append({'sampler':len(samplers)-1,'target':{'node':node,'path':'weights'}})
                meshes.append(mesh)
        model={'asset':{'version':'2.0','generator':'NoContent original Skybox asset builder'},'scene':0,'scenes':[{'nodes':[0]}],
            'nodes':nodes,'meshes':meshes, 'buffers':[{'byteLength':len(data)}],
            'bufferViews':views,'accessors':accessors,'materials':materials,'images':images,
            'textures':[{'sampler':0,'source':i} for i in range(len(images))],
            'samplers':[{'magFilter':9729,'minFilter':9987,'wrapS':10497,'wrapT':10497}]}
        if channels:model['animations']=[{'name':'wind','samplers':samplers,'channels':channels}]
        decoded=sum(a['count']*{'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']] for a in accessors)
        assert decoded<=2000000,('decoded_value_limit',name,decoded)
        raw=json.dumps(model,separators=(',',':')).encode();raw+=b' '*((-len(raw))%4);data.extend(b'\0'*((-len(data))%4))
        glb=struct.pack('<III',0x46546c67,2,28+len(raw)+len(data))+struct.pack('<II',len(raw),0x4e4f534a)+raw+struct.pack('<II',len(data),0x004e4942)+data
        (ROOT/f'models/{name}.glb').write_bytes(glb)
        points=np.concatenate([np.asarray(v)[:,:3] for v in self.groups.values()])
        return {'triangles':sum(len(v)//3 for v in self.groups.values()),'bounds_min':points.min(axis=0).tolist(),'bounds_max':points.max(axis=0).tolist(),'bytes':len(glb),'decoded_values':decoded,'wind_groups':len(channels),'wind_strength':WIND_STRENGTH}

from sky_island_geometry import build,height,RECTS,TREE_LEAVES,TREE_MAIN_BRANCHES,TREE_SECONDARY_BRANCHES,TREE_TWIGS,TREE_CROWN_SPREAD
island,tree,terrain=build(Mesh,R)
# The native terrain layer draws the meadow surface. Keep only the cliff mesh.
for material in ('grass','blade'):
    del island.groups[material]
summary={'island':island.save('island'),'tree':tree.save('tree')}
summary['tree'].update(leaves=TREE_LEAVES,main_branches=TREE_MAIN_BRANCHES,secondary_branches=TREE_MAIN_BRANCHES*TREE_SECONDARY_BRANCHES,twigs=TREE_MAIN_BRANCHES*TREE_SECONDARY_BRANCHES*TREE_TWIGS,crown_spread=TREE_CROWN_SPREAD)
assert abs(summary['island']['bounds_max'][0]-summary['island']['bounds_min'][0]-37)<1e-6
assert abs(summary['island']['bounds_max'][2]-summary['island']['bounds_min'][2]-24)<1e-6
assert abs(summary['tree']['bounds_min'][1])<1e-6 and abs(summary['tree']['bounds_max'][1]-19)<1e-6
summary['terrain']={'collider_triangles':len(terrain),'surface_min':min(y for t in terrain for y in t[1::3]),'surface_max':max(y for t in terrain for y in t[1::3])}
(ROOT/'models/metrics.json').write_text(json.dumps(summary,indent=2)+'\n')
# Generated data stays inside the regular mod; no filesystem access at runtime.
tiles=[]
for x0,x1,z0,z1 in RECTS:
    nx,nz=round((x1-x0)*2),round((z1-z0)*2)
    # 17 samples per axis is the heightfield API limit. Use row-major Z then X.
    for iz in range(0,nz,16):
        for ix in range(0,nx,16):
            columns,rows=min(16,nx-ix)+1,min(16,nz-iz)+1
            x,z=x0+ix*.5,z0+iz*.5
            heights=[round(height(x+col*.5,z+row*.5),6) for row in range(rows) for col in range(columns)]
            tiles.append((x,z,columns,rows,heights))
tiles.sort(key=lambda t:(t[0]+(t[2]-1)*.25+13)**2+(t[1]+(t[3]-1)*.25-7)**2)
text='local terrainGrids={\n'
for x,z,columns,rows,heights in tiles:
    text+=f' {{x={x},z={z},columns={columns},rows={rows},heights={{'+','.join(map(str,heights))+'}},\n'
text+='}\n'
main=ROOT/'client/main.lua';source=main.read_text();begin='-- BEGIN GENERATED TERRAIN\n';end='-- END GENERATED TERRAIN\n'
if begin in source:source=source[:source.index(begin)]+source[source.index(end)+len(end):]
main.write_text(begin+text+end+source)
assert len(main.read_bytes())<=64*1024,'Lua entry must retain the normal script size quota'
print(json.dumps(summary,indent=2))
