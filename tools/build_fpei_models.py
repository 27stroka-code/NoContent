"""Build the static FPEI scene mesh from the checked-in layout. Physics remains in Lua regions."""
from pathlib import Path
import struct,json,collections
from fpei_geometry import rounded_box
root=Path(__file__).resolve().parents[1];mod=root/'mods/fpei_plot';(mod/'models').mkdir(exist_ok=True)
recipes=json.loads((mod/'server/prefabs.json').read_text(encoding='utf-8'))
recipes.pop('fpei_plot.signs_model',None)
rows=[line.split('\t')for line in(root/'art/fpei/layout.tsv').read_text().splitlines()]
def build(group):
 blob=bytearray();views=[];accessors=[];materials=[];images=[];textures=[];batches=collections.defaultdict(lambda:[[],[],[]])
 def add(data,target=None):
  while len(blob)%4:blob.append(0)
  view={'buffer':0,'byteOffset':len(blob),'byteLength':len(data)}
  if target:view['target']=target
  views.append(view);blob.extend(data);return len(views)-1
 def accessor(values,width):
  flat=[v for item in values for v in item];idx=add(struct.pack('<'+'f'*len(flat),*flat),34962)
  a={'bufferView':idx,'componentType':5126,'count':len(values),'type':{2:'VEC2',3:'VEC3'}[width]}
  if width==3:a.update(min=[min(v[i]for v in values)for i in range(3)],max=[max(v[i]for v in values)for i in range(3)])
  accessors.append(a);return len(accessors)-1
 matidx={}
 selected=[row for row in rows if row[0]==('signs'if group.startswith('signs_')else group)]
 if group=='signs_a':selected=selected[:4]
 if group=='signs_b':selected=selected[4:]
 for row in selected:
  _,prefab,*numbers=row;x,y,z,sx,sy,sz=map(float,numbers);part=recipes[prefab]['parts'][0]
  if prefab not in matidx:
   mat={'name':prefab,'pbrMetallicRoughness':{'baseColorFactor':part['color']+[1],'metallicFactor':.4 if prefab.endswith(('steel','dark'))else 0,'roughnessFactor':.76},'doubleSided':False,'alphaMode':'MASK','alphaCutoff':.1}
   if prefab.endswith('steel'):
    mat['pbrMetallicRoughness'].update(baseColorFactor=[.58,.62,.64,1],metallicFactor=.9,roughnessFactor=.49)
   elif prefab.endswith('dark'):
    mat['pbrMetallicRoughness'].update(metallicFactor=.12,roughnessFactor=.6)
   texture='textures/brushed-steel.png'if prefab.endswith('steel')else part.get('texture')
   if texture:
    idx=add((mod/texture).read_bytes());images.append({'bufferView':idx,'mimeType':'image/png'});textures.append({'source':len(images)-1,'sampler':0});mat['pbrMetallicRoughness']['baseColorTexture']={'index':len(textures)-1}
   matidx[prefab]=len(materials);materials.append(mat)
  out=batches[matidx[prefab]];size=[part['size'][0]*sx,part['size'][1]*sy,part['size'][2]*sz]
  if group=='architecture' and not prefab.endswith('concrete'):
   for item in rounded_box(size,[x,y,z],False):
    for k in range(3):out[k].append(item[k])
   continue
  # Oriented faces, CCW from outside; project physical distances for concrete tiling.
  for normal,u,v in [((1,0,0),(0,0,-1),(0,1,0)),((-1,0,0),(0,0,1),(0,1,0)),((0,1,0),(1,0,0),(0,0,-1)),((0,-1,0),(1,0,0),(0,0,1)),((0,0,1),(1,0,0),(0,1,0)),((0,0,-1),(-1,0,0),(0,1,0))]:
   axis=next(i for i,n in enumerate(normal)if n);ua=next(i for i,n in enumerate(u)if n);va=next(i for i,n in enumerate(v)if n)
   corners=[]
   for a,b in [(-1,-1),(1,-1),(1,1),(-1,1)]:
    p=[x,y,z];p[axis]+=normal[axis]*size[axis]/2;p[ua]+=u[ua]*size[ua]/2*a;p[va]+=v[va]*size[va]/2*b
    uv=[(a+1)/2,(1-b)/2]
    if prefab.endswith(('concrete','steel')):uv=[uv[0]*size[ua]/2,uv[1]*size[va]/2]
    corners.append((p,normal,uv))
   for i in [0,1,2,0,2,3]:
    for k in range(3):out[k].append(corners[i][k])
 primitives=[]
 for mat,(pos,norm,uv)in batches.items():
  idx=add(struct.pack('<'+'H'*len(pos),*range(len(pos))),34963);accessors.append({'bufferView':idx,'componentType':5123,'count':len(pos),'type':'SCALAR','min':[0],'max':[len(pos)-1]});indices=len(accessors)-1
  primitives.append({'attributes':{'POSITION':accessor(pos,3),'NORMAL':accessor(norm,3),'TEXCOORD_0':accessor(uv,2)},'indices':indices,'material':mat,'mode':4})
 data={'asset':{'version':'2.0','generator':'NoContent FPEI native geometry'},'scene':0,'scenes':[{'nodes':[0]}],'nodes':[{'mesh':0}],'meshes':[{'primitives':primitives}],'buffers':[{'byteLength':len(blob)}],'bufferViews':views,'accessors':accessors,'materials':materials,'images':images,'textures':textures,'samplers':[{'magFilter':9729,'minFilter':9987,'wrapS':10497,'wrapT':10497}]}
 encoded=json.dumps(data,separators=(',',':')).encode();encoded+=b' '*((-len(encoded))%4);blob.extend(b'\0'*((-len(blob))%4))
 glb=struct.pack('<III',0x46546c67,2,12+8+len(encoded)+8+len(blob))+struct.pack('<II',len(encoded),0x4e4f534a)+encoded+struct.pack('<II',len(blob),0x004e4942)+blob
 (mod/'models'/f'{group}.glb').write_bytes(glb)
 name='fpei_plot.'+group+'_model';recipes[name]={'label':group,'parts':[{'shape':'box','size':[.02,.02,.02],'color':[.1,.1,.1],'offset':[0,-3,0]}],'physics':{'type':'static','mass':.1,'colliders':[{'shape':'box','size':[.02,.02,.02],'offset':[0,-3,0]}]},'world_model':f'models/{group}.glb'}
 print(group,len(glb),'bytes')
for group in ['architecture','signs_a','signs_b']:build(group)
(mod/'server/prefabs.json').write_text(json.dumps(recipes,indent=2),encoding='utf-8')
p=mod/'manifest.json';manifest=json.loads(p.read_text());manifest['content']=list(recipes);p.write_text(json.dumps(manifest,indent=2),encoding='utf-8')
