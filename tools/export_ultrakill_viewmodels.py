"""Build self-contained animated GLBs from the read-only research dump.

Does not open or modify the original game. Textures remain under textures/ in
the mod; the GLBs embed the same bytes for deterministic folder/ZIP loading.
"""
import argparse, copy, json, math, pathlib, struct, zlib
import numpy as np

ROOTS = {'revolver':'-7511849321870806455','shotgun':'-1873881408925234490',
         'railgun':'8924489837832637247','leftarm':'5376413889931943055'}
ANIMROOT = {'revolver':'-6313515244339285431','shotgun':'-8462601453751072058',
            'railgun':'-8082267168394441921','leftarm':'-68182032824296305'}
CLIPS = {
 'revolver': {'idle':-8811841843237236828,'equip':-9174794534964703324,'fire':-6150072984678183004,'alternate':-3174424775439757404},
 'shotgun': {'idle':3002053148637238115,'equip':-8460087555440209053,'fire':3251153647528678243,'alternate':5854508908447765347},
 'railgun': {'equip':-4672435009956444271,'fire':2116263031639541649},
 'leftarm': {'punch':1364297264935895462},
}
TEXTURES = {'revolver':{'Revolver_Body':'revolver-texture--1496017699981743312.png',
 'Revolver_Cylinder':'revolver-texture--1496017699981743312.png','RightArm':'revolver-texture--4660200503893044416.png'},
 'shotgun':{'Shotgun_New':'shotgun-texture-5534205117204988134.png'},
 'railgun':{},'leftarm':{'Feedbacker':'leftarm-texture--4954287333545946189.png'}}

def load(path): return json.loads(path.read_text(encoding='utf-8-sig'))
def components(d,n=3): return [d[k] for k in ('x','y','z','w')[:n]]
def reflect(v,kind):
 v=list(v)
 if kind=='translation':v[0]=-v[0]
 if kind=='rotation':v[1]=-v[1];v[2]=-v[2]
 return v

class Clip:
 def __init__(self,d):
  self.d=d; self.duration=d['m_MuscleClip']['m_StopTime'];c=d['m_MuscleClip']['m_Clip']['data'];self.c=c
  self.frames=[];data=c['m_StreamedClip']['data'];raw=struct.pack('<'+'I'*len(data),*data);offset=0
  while offset<len(raw):
   time,count=struct.unpack_from('<fi',raw,offset);offset+=8;keys=[]
   for _ in range(count):keys.append(struct.unpack_from('<iffff',raw,offset));offset+=20
   self.frames.append((time,keys))
 def sample(self,t):
  vals={}
  for time,keys in self.frames:
   if time>t:break
   for index,a,b,c,v in keys:
    dt=max(0,t-time) if time>=0 else 0
    vals[index]=((a*dt+b)*dt+c)*dt+v
  start=self.c['m_StreamedClip']['curveCount'];dense=self.c['m_DenseClip'];count=dense['m_CurveCount']
  if count:
   frame=max(0,min(dense['m_FrameCount']-1,t*dense['m_SampleRate']));i=int(frame);j=min(i+1,dense['m_FrameCount']-1);mix=frame-i;a=dense['m_SampleArray']
   for k in range(count):vals[start+k]=a[i*count+k]*(1-mix)+a[j*count+k]*mix
  for i,v in enumerate(self.c['m_ConstantClip']['data']):vals[start+count+i]=v
  out=[];offset=0
  for b in self.d['m_ClipBindingConstant']['genericBindings']:
   attr=b['attribute'];n=4 if attr==2 else 3 if attr in (1,3,4) else 1
   if b['typeID']==4 and attr in (1,2,3):out.append((b['path'],{1:'translation',2:'rotation',3:'scale'}[attr],[vals[offset+i] for i in range(n)]))
   offset+=n
  return out

class GLB:
 def __init__(self):
  self.bin=bytearray();self.doc={'asset':{'version':'2.0','generator':'NoContent local research importer'},'scene':0,'scenes':[{'nodes':[]}],
   'nodes':[],'meshes':[],'skins':[],'animations':[],'materials':[],'textures':[],'images':[],
   'samplers':[{'magFilter':9728,'minFilter':9728,'wrapS':10497,'wrapT':10497}],
   'buffers':[],'bufferViews':[],'accessors':[],'extensionsUsed':['KHR_materials_unlit']}
 def blob(self,data):
  self.bin.extend(b'\0'*((-len(self.bin))%4));off=len(self.bin);self.bin.extend(data)
  self.doc['bufferViews'].append({'buffer':0,'byteOffset':off,'byteLength':len(data)})
  return len(self.doc['bufferViews'])-1
 def accessor(self,values,kind='VEC3',dtype='<f4'):
  a=np.asarray(values,dtype=dtype);a=a.reshape((len(a),-1));assert np.isfinite(a).all()
  view=self.blob(a.tobytes());d={'bufferView':view,'componentType':{'<f4':5126,'<u2':5123,'<u4':5125}[dtype],'count':len(a),'type':kind}
  if kind!='MAT4':d.update(min=a.min(axis=0).tolist(),max=a.max(axis=0).tolist())
  self.doc['accessors'].append(d);return len(self.doc['accessors'])-1
 def material(self,texture):
  key=texture.name
  for i,m in enumerate(self.doc['materials']):
   if m['name']==key:return i
  self.doc['images'].append({'bufferView':self.blob(texture.read_bytes()),'mimeType':'image/png'})
  self.doc['textures'].append({'source':len(self.doc['images'])-1,'sampler':0})
  self.doc['materials'].append({'name':key,'doubleSided':True,'pbrMetallicRoughness':{'baseColorTexture':{'index':len(self.doc['textures'])-1},'metallicFactor':0,'roughnessFactor':1},'extensions':{'KHR_materials_unlit':{}}})
  return len(self.doc['materials'])-1
 def save(self,path):
  self.bin.extend(b'\0'*((-len(self.bin))%4));self.doc['buffers']=[{'byteLength':len(self.bin)}]
  data=json.dumps(self.doc,separators=(',',':')).encode();data+=b' '*((-len(data))%4)
  path.write_bytes(struct.pack('<III',0x46546c67,2,28+len(data)+len(self.bin))+struct.pack('<II',len(data),0x4e4f534a)+data+struct.pack('<II',len(self.bin),0x004e4942)+self.bin)

def export(source,out,label):
 ts=load(source/'transforms.json');names=load(source/'names.json');g=GLB();ids={};root=ROOTS[label]
 def node(tid):
  if tid in ids:return ids[tid]
  t=ts[tid];idx=len(g.doc['nodes']);ids[tid]=idx
  g.doc['nodes'].append({'name':names[str(t['m_GameObject']['m_PathID'])],
   'translation':reflect(components(t['m_LocalPosition']),'translation'),
   'rotation':reflect(components(t['m_LocalRotation'],4),'rotation'),'scale':components(t['m_LocalScale'])})
  kids=[node(str(p['m_PathID'])) for p in t['m_Children']]
  if kids:g.doc['nodes'][idx]['children']=kids
  return idx
 g.doc['scenes'][0]['nodes']=[node(root)]
 lookup={}
 def paths(tid,path=''):
  lookup[zlib.crc32(path.encode())]=ids[tid]
  for p in ts[tid]['m_Children']:
   cid=str(p['m_PathID']);n=names[str(ts[cid]['m_GameObject']['m_PathID'])];paths(cid,(path+'/' if path else '')+n)
 paths(ANIMROOT[label])
 clips={name:Clip(load(source/('animation-'+str(cid)+'.json'))) for name,cid in CLIPS[label].items()}
 initial=clips.get('idle',clips.get('equip',clips.get('punch')))
 t=0 if 'idle' in clips else initial.duration-.001
 for path,kind,v in initial.sample(t):
  if path in lookup:g.doc['nodes'][lookup[path]][kind]=reflect(v,kind)
 # Bind matrices and vertex data are converted with the same reflection.
 H=np.diag([-1,1,1,1])
 for rr in load(source/(label+'-renderers.json')):
  if rr['name']=='PunchZone':continue
  comp=str(rr['component']);mesh=load(source/(label+'-mesh-'+comp+'.json'));renderer=load(source/(label+'-'+comp+'.json'))
  verts=np.asarray(mesh['vertices']);verts[:,0]*=-1;uv=np.asarray(mesh['uv']);uv[:,1]=1-uv[:,1]
  attributes={'POSITION':g.accessor(verts),'TEXCOORD_0':g.accessor(uv,'VEC2')}
  if mesh['bones']:
   joints=np.zeros((len(verts),4),dtype=np.uint16);weights=np.zeros((len(verts),4))
   for i,bones in enumerate(mesh['bones']):
    weights_i=(mesh['weights'][i] if mesh['weights'] else [1.])
    for k,(b,w) in enumerate(zip(bones,weights_i)):
     if k<4:joints[i,k]=b;weights[i,k]=w
   weights/=np.maximum(weights.sum(axis=1,keepdims=True),1e-8)
   attributes.update(JOINTS_0=g.accessor(joints,'VEC4','<u2'),WEIGHTS_0=g.accessor(weights,'VEC4'))
   matrices=[(H@np.array([[v['e'+str(i)+str(j)] for j in range(4)] for i in range(4)])@H).T.reshape(16) for v in mesh['bindposes']]
   skin={'joints':[ids[str(b['m_PathID'])] for b in renderer['m_Bones']],'inverseBindMatrices':g.accessor(matrices,'MAT4')}
   g.doc['skins'].append(skin);g.doc['nodes'][ids[rr['transform']]]['skin']=len(g.doc['skins'])-1
  texture=TEXTURES[label].get(rr['name'],'railgun-texture--66959777525590446.png')
  src=source/texture
  if not src.exists():raise RuntimeError('Missing texture '+str(src))
  (out/'textures'/texture).write_bytes(src.read_bytes())
  idx=np.asarray(mesh['indices'],dtype=np.uint16).reshape(-1,3)[:,[0,2,1]].reshape(-1)
  g.doc['meshes'].append({'name':rr['name'],'primitives':[{'attributes':attributes,'indices':g.accessor(idx,'SCALAR','<u2'),'material':g.material(src)}]})
  g.doc['nodes'][ids[rr['transform']]]['mesh']=len(g.doc['meshes'])-1
 # Only the revolver carries a visible gripping arm. Other weapon viewmodels
 # retain their original gun meshes and animations without a borrowed arm.
 displayBars=[]
 if label=='revolver':
  monitor=next(tid for tid,t in ts.items() if t['m_GameObject']['m_PathID']==-706498540916395447)
  if monitor in ids:
   def pngchunk(kind,data):return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
   pixel=out/'textures/charge-pixel.png';pixel.write_bytes(b'\x89PNG\r\n\x1a\n'+pngchunk(b'IHDR',struct.pack('>IIBBBBB',1,1,8,6,0,0,0))+pngchunk(b'IDAT',zlib.compress(b'\x00\xff\xff\xff\xff'))+pngchunk(b'IEND',b''))
   material=g.material(pixel);g.doc['materials'][material]['pbrMetallicRoughness']['baseColorFactor']=[.02,.85,1,1];v=[];indices=[]
   rectangles=[(.25,.10,.75,.14),(.25,.86,.75,.90),(.25,.10,.30,.90),(.70,.10,.75,.90)]
   for x0,y0,x1,y1 in rectangles:
    n=len(v);v.extend([[-(x-.5),y-.5,-.012] for x,y in [(x0,y0),(x1,y0),(x0,y1),(x1,y1)]]);indices.extend([n,n+1,n+3,n,n+3,n+2])
   g.doc['meshes'].append({'name':'ChargeDisplay','primitives':[{'attributes':{'POSITION':g.accessor(v),'TEXCOORD_0':g.accessor([[0,0]]*len(v),'VEC2')},'indices':g.accessor(indices,'SCALAR','<u2'),'material':material}]});g.doc['nodes'][ids[monitor]]['mesh']=len(g.doc['meshes'])-1
   for y in [.22,.39,.56,.73]:
    v=[[.14,0,-.012],[-.14,0,-.012],[.14,.09,-.012],[-.14,.09,-.012]]
    g.doc['meshes'].append({'name':'ChargeSegment','primitives':[{'attributes':{'POSITION':g.accessor(v),'TEXCOORD_0':g.accessor([[0,0]]*4,'VEC2')},'indices':g.accessor([0,1,3,0,3,2],'SCALAR','<u2'),'material':material}]})
    node=len(g.doc['nodes']);displayBars.append(node)
    g.doc['nodes'].append({'name':'ChargeSegment'+str(len(displayBars)),'mesh':len(g.doc['meshes'])-1,'translation':[0,y-.5,0]})
    g.doc['nodes'][ids[monitor]].setdefault('children',[]).append(node)
 for name,clip in clips.items():
  times=np.linspace(0,clip.duration,max(2,math.ceil(clip.duration*60)+1));samples=[clip.sample(float(t)) for t in times]
  # The source Shoot clip lasts 2/3 s. Fit its complete recoil/recovery to
  # Piercer's 0.49 s primary cycle; alternate recovery is a separate 2.5 s lockout.
  playbackTimes=times*(.49/clip.duration) if label=='revolver' and name=='fire' else times
  anim={'name':name,'samplers':[],'channels':[]};timeAccessor=g.accessor(playbackTimes,'SCALAR')
  for i,(path,kind,_) in enumerate(samples[0]):
   if path not in lookup:continue
   values=np.array([reflect(sample[i][2],kind) for sample in samples])
   if kind=='rotation':
    values/=np.maximum(np.linalg.norm(values,axis=1,keepdims=True),1e-9)
    for j in range(1,len(values)):
     if np.dot(values[j-1],values[j])<0:values[j]*=-1
   anim['samplers'].append({'input':timeAccessor,'output':g.accessor(values,'VEC4' if kind=='rotation' else 'VEC3'),'interpolation':'LINEAR'})
   anim['channels'].append({'sampler':len(anim['samplers'])-1,'target':{'node':lookup[path],'path':kind}})
  g.doc['animations'].append(anim)
 # The original railgun's settled equip pose is its resting state.
 if 'idle' not in clips and label!='leftarm':
  idle=copy.deepcopy(g.doc['animations'][0]);idle['name']='idle';idle['channels']=[];idle['samplers']=[]
  timeAccessor=g.accessor([0.,1.],'SCALAR')
  for path,kind,v in initial.sample(initial.duration-.001):
   if path not in lookup:continue
   idle['samplers'].append({'input':timeAccessor,'output':g.accessor([reflect(v,kind)]*2,'VEC4' if kind=='rotation' else 'VEC3')})
   idle['channels'].append({'sampler':len(idle['samplers'])-1,'target':{'node':lookup[path],'path':kind}})
  g.doc['animations'].append(idle)
 if label=='leftarm':
  # Preserve the full authored Feedbacker framing in the 90-degree weapon layer.
  g.doc['nodes'].append({'name':'NoContentPunchPlacement','children':g.doc['scenes'][0]['nodes'],'translation':[0,0,0],'scale':[1,1,1]})
  g.doc['scenes'][0]['nodes']=[len(g.doc['nodes'])-1]
 if label=='revolver':
  # Shake the complete gun and gripping arm together, independently of the
  # source skeleton. Other clips explicitly restore the neutral transform.
  rig=len(g.doc['nodes'])
  g.doc['nodes'].append({'name':'PiercerChargeShake','children':g.doc['scenes'][0]['nodes']})
  g.doc['scenes'][0]['nodes']=[rig]
  def track(anim,node,kind,times,values):
   anim['channels'].append({'sampler':len(anim['samplers']),'target':{'node':node,'path':kind}})
   anim['samplers'].append({'input':g.accessor(times,'SCALAR'),'output':g.accessor(values,'VEC4' if kind=='rotation' else 'VEC3'),'interpolation':'LINEAR'})
  for anim in g.doc['animations']:
   track(anim,rig,'translation',[0.,.01],[[0,0,0]]*2)
   track(anim,rig,'rotation',[0.,.01],[[0,0,0,1]]*2)
   if anim['name']=='alternate':
    # Preserve the original firing motion, but keep its settled pose on screen
    # until all four monitor segments drain over the 2.5-second lockout.
    times=np.linspace(0,2.5,151)
    for i,node in enumerate(displayBars):
     values=[[1,max(0,min(1,4*(1-t/2.5)-i)),1] for t in times]
     track(anim,node,'scale',times,values)
   else:
    for node in displayBars:track(anim,node,'scale',[0.,.01],[[1,1,1]]*2)
  charge={'name':'charge','samplers':[],'channels':[]}
  times=np.linspace(0,60,3601);rng=np.random.default_rng(1229490)
  envelope=np.minimum(1,np.asarray(times)/.5)
  translation=rng.uniform(-1,1,(len(times),3))*(.018*envelope[:,None])
  rotation=rng.uniform(-1,1,(len(times),4));rotation[:,:3]*=.017*envelope[:,None];rotation[:,3]=1
  rotation/=np.linalg.norm(rotation,axis=1)[:,None]
  track(charge,rig,'translation',times,translation)
  track(charge,rig,'rotation',times,rotation)
  # Include the idle skeleton pose, so starting a charge during equip cannot
  # leave bones frozen in an intermediate draw animation.
  idle=next(a for a in g.doc['animations'] if a['name']=='idle')
  for channel in idle['channels']:
   if channel['target']['node'] in displayBars+[rig]:continue
   charge['channels'].append({'sampler':len(charge['samplers']),'target':copy.deepcopy(channel['target'])})
   charge['samplers'].append(copy.deepcopy(idle['samplers'][channel['sampler']]))
  for i,node in enumerate(displayBars):
   fillTimes=np.linspace(0,1.2,73)
   track(charge,node,'scale',fillTimes,[[1,max(0,min(1,4*t/1.2-i)),1] for t in fillTimes])
  g.doc['animations'].append(charge)
 g.save(out/'models'/(label+'.glb'))
 if label=='shotgun':
  from add_shotgun_smoke_nodes import add_nodes
  add_nodes(out/'models'/(label+'.glb'))
 print(label,len(g.doc['nodes']),'nodes',len(g.doc['skins']),'skins',[(a['name'],len(a['channels'])) for a in g.doc['animations']])

if __name__=='__main__':
 ap=argparse.ArgumentParser();ap.add_argument('--research',type=pathlib.Path,required=True);ap.add_argument('--mod',type=pathlib.Path,required=True);args=ap.parse_args()
 (args.mod/'models').mkdir(exist_ok=True);(args.mod/'textures').mkdir(exist_ok=True)
 for label in ROOTS:export(args.research,args.mod,label)
