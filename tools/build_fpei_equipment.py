"""Bevelled PBR equipment for FPEI. This changes visual assets only, never physics recipes."""
from pathlib import Path
import json,struct,math,collections
from fpei_geometry import rounded_box
root=Path(__file__).resolve().parents[1];mod=root/'mods/fpei_plot';recipes=json.loads((mod/'server/prefabs.json').read_text(encoding='utf-8'))
steel=mod/'textures/brushed-steel.png'
if not steel.exists():raise SystemExit('Generate textures/brushed-steel.png before building equipment')
def dot(a,b):return sum(x*y for x,y in zip(a,b))
def sub(a,b):return [x-y for x,y in zip(a,b)]
def cross(a,b):return[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
def bevel_faces(size,offset):
 return rounded_box(size,offset,True)
def equipment(name):
 recipe=recipes['fpei_plot.'+name];batches=collections.defaultdict(lambda:[[],[],[]]);mats=[];kinds={}
 for part in recipe['parts']:
  if part['shape']!='box':continue
  c=part['color'];yellow=c[0]>.5 and c[1]>.25 and c[2]<.25;black=max(c)<.12
  kind='paint'if yellow else'rubber'if black and name=='plug'else'black'if black else'steel'
  if kind not in kinds:
   if kind=='steel':color=[.58,.62,.64,1];metal,rough=.9,.49
   elif kind=='paint':color=[.67,.43,.07,1];metal,rough=.04,.59
   elif kind=='rubber':color=[.035,.04,.036,1];metal,rough=0,.86
   else:color=[.055,.065,.065,1];metal,rough=.12,.6
   pbr={'baseColorFactor':color,'metallicFactor':metal,'roughnessFactor':rough}
   if kind=='steel':pbr['baseColorTexture']={'index':0}
   kinds[kind]=len(mats);mats.append({'name':kind,'pbrMetallicRoughness':pbr,'alphaMode':'MASK','alphaCutoff':.1})
  out=batches[kinds[kind]]
  for item in bevel_faces(part['size'],part.get('offset',[0,0,0])):
   for k in range(3):out[k].append(item[k])
 blob=bytearray();views=[];accessors=[]
 def add(data,target=None):
  while len(blob)%4:blob.append(0)
  view={'buffer':0,'byteOffset':len(blob),'byteLength':len(data)}
  if target:view['target']=target
  views.append(view);blob.extend(data);return len(views)-1
 def attr(data,width):
  flat=[v for p in data for v in p];view=add(struct.pack('<'+'f'*len(flat),*flat),34962);a={'bufferView':view,'componentType':5126,'count':len(data),'type':{2:'VEC2',3:'VEC3'}[width]}
  if width==3:a.update(min=[min(p[k]for p in data)for k in range(3)],max=[max(p[k]for p in data)for k in range(3)])
  accessors.append(a);return len(accessors)-1
 image=add(steel.read_bytes());primitives=[]
 for mat,(pos,norm,uv)in batches.items():
  view=add(struct.pack('<'+'H'*len(pos),*range(len(pos))),34963);accessors.append({'bufferView':view,'componentType':5123,'count':len(pos),'type':'SCALAR'});indices=len(accessors)-1
  primitives.append({'attributes':{'POSITION':attr(pos,3),'NORMAL':attr(norm,3),'TEXCOORD_0':attr(uv,2)},'indices':indices,'material':mat})
 data={'asset':{'version':'2.0','generator':'FPEI bevelled PBR equipment'},'scene':0,'scenes':[{'nodes':[0]}],'nodes':[{'mesh':0}],'meshes':[{'primitives':primitives}],'buffers':[{'byteLength':len(blob)}],'bufferViews':views,'accessors':accessors,'materials':mats,'images':[{'bufferView':image,'mimeType':'image/png'}],'textures':[{'source':0,'sampler':0}],'samplers':[{'magFilter':9729,'minFilter':9987,'wrapS':10497,'wrapT':10497}]}
 js=json.dumps(data,separators=(',',':')).encode();js+=b' '*((-len(js))%4);blob.extend(b'\0'*((-len(blob))%4));out=mod/'models'/f'{name}-pbr.glb'
 out.write_bytes(struct.pack('<III',0x46546c67,2,28+len(js)+len(blob))+struct.pack('<II',len(js),0x4e4f534a)+js+struct.pack('<II',len(blob),0x004e4942)+blob)
 recipe['world_model']='models/'+out.name
 print(name,len(pos),'last primitive vertices;',out.stat().st_size,'bytes')
for name in ['plate','load','carriage','door','pin','lever','plug','cctv']:equipment(name)
(mod/'server/prefabs.json').write_text(json.dumps(recipes,indent=2),encoding='utf-8')
