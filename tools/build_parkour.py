"""Original Parkour geometry. design.json -> GLB, route.json and compact Lua data."""
from pathlib import Path
import sys,json,math,io,argparse,random
import numpy as np
from PIL import Image
from parkour_art import MatteMesh as WorldMesh, rounded as art_rounded, palette_at, architecture, configure
ROOT=Path(__file__).resolve().parents[1];MOD=ROOT/'mods/parkour'
parser=argparse.ArgumentParser();parser.add_argument('--sections',type=int,default=23);parser.add_argument('--output',type=Path);args=parser.parse_args()
design=json.loads((MOD/'data/design.json').read_text(encoding='utf-8'));assert 1<=args.sections<=len(design['sections'])
configure(design)
if args.output:MOD=args.output.resolve()
for folder in ['client','server','models','ui','data']:(MOD/folder).mkdir(parents=True,exist_ok=True)
if args.output:
 import shutil
 for folder in ('materials','shaders','textures'):
  shutil.copytree(ROOT/'mods/parkour'/folder,MOD/folder,dirs_exist_ok=True)
 (MOD/'ui/hud.json').write_bytes((ROOT/'mods/parkour/ui/hud.json').read_bytes())
 (MOD/'data/design.json').write_text(json.dumps(design,ensure_ascii=False,indent=2),encoding='utf-8')
sections=design['sections'][:args.sections]
white=io.BytesIO();Image.new('RGB',(2,2),(255,255,255)).save(white,format='PNG')
materials={'matte':dict(texture=white.getvalue(),roughness=design.get('roughness',.92))}
def rounded(mesh,center,size,color):
 art_rounded(mesh,center,size,color,design['bevel'])
def ramp(mesh,first,last,width,color):
 a=np.array(first,float);b=np.array(last,float);v=b-a;v[1]=0;v/=np.linalg.norm(v);side=np.array([-v[2],0,v[0]])*width/2
 top=[a-side,a+side,b+side,b-side]
 if np.cross(top[1]-top[0],top[2]-top[0])[1]<0:top.reverse()
 bot=[p-np.array([0,.3,0])for p in top];faces=[top,list(reversed(bot))]+[[top[i],bot[i],bot[(i+1)%4],top[(i+1)%4]]for i in range(4)]
 for face in faces:mesh.quad('matte',face,tint=color)
 return [[round(float(c),5) for p in (f[0],f[1],f[2])for c in p]for f in faces]+[[round(float(c),5)for p in (f[0],f[2],f[3])for c in p]for f in faces]
def section_timing(zone, final_section):
 # Authored seed: an irregular course that stays fixed across reloads and attempts.
 rng=random.Random(91_621+zone*381)
 first=rng.sample(range(5,15),2)
 second=rng.sample(range(31,48) if final_section else range(58,76),2)
 kinds=['sprint','sprint','brake','brake']
 rng.shuffle(kinds)
 special={}
 for step,kind in zip(first+second,kinds):
  distance=rng.uniform(6.83,7.01) if kind=='sprint' else rng.uniform(3.32,3.64)
  special[step]=(kind,distance)
 bonus=[rng.uniform(.18,1.0) for _ in range(80)]
 return special,bonus


def spacing_bonus(zone, step, layout, bonus):
 if (zone==0 and step<=2) or (layout==5 and 16<=step<=29):
  return 0.0
 strength=min(1.87,1.28+zone*.032)
 extra=strength*bonus[step]
 # This outer ledge has a narrow landing and a sideways approach.
 if zone==18 and step==41:
  return min(extra,.36)
 return extra


def section_composition(zone):
 if zone < 4:
  return 0
 if zone < 10:
  return 1
 if zone < 17:
  return 2
 if zone < 21:
  return 3
 return 4

def alternate_path(zone, nodes, finish=None):
 """An unmarked bypass across the inside or outside of a cluster."""
 composition=section_composition(zone)
 start=57 if finish else (31 + (zone % 3) * 3)
 end=80 if finish else start+20
 supports=[]
 for k in range(start+1,end):
  n=nodes[k]
  normal=np.array([n['x'],n['z']])
  normal/=np.linalg.norm(normal)
  # Turn into the architectural recess gradually at either end.
  edge=min(k-start,end-k)
  offset=min(4.65,2.8+.72*(edge-1))
  if finish and k==79:
   offset=2.3
  offset*=1 if composition in (1,3) else -1
  x,z=np.array([n['x'],n['z']])+normal*offset
  span=[(2.4,2.1),(1.8,2.5),(2.7,1.8),(1.65,2.45),(2.1,2.2)][composition]
  if abs(normal[0])>abs(normal[1]):
   span=span[::-1]
  # Occasional broader architectural shelves give the path irregular rhythm.
  sx,sz=(2.7,2.7) if edge>2 and k%6==0 else span
  depth=1.1 if k%3==0 else .46
  supports.append(dict(id=f'alt-{zone:02}-{k:02}',section=zone,x=round(x,2),y=n['y'],
                       z=round(z,2),sx=round(sx+.15,2),sz=round(sz+.15,2),depth=depth,ramp=False))
 return [nodes[start],*supports,finish or nodes[end]]

def touches_route(record, zone, edges):
 x,y,z,sx,sy,sz,_=record
 y+=zone*100
 for a,b in edges:
  if y+sy/2<=min(a['y'],b['y'])-.04 or y-sy/2>=max(a['y'],b['y'])+2.88:
   continue
  footprint=max(a['sx'],b['sx'],a['sz'],b['sz'])/2
  margin=footprint+.3
  if (min(a['x'],b['x'])-margin<x+sx/2 and max(a['x'],b['x'])+margin>x-sx/2
      and min(a['z'],b['z'])-margin<z+sz/2 and max(a['z'],b['z'])+margin>z-sz/2):
   return True
 return False

def cut_for_passage(record, zone, edges, cuts=2):
 if not touches_route(record,zone,edges):
  return [record]
 axis=max(range(3),key=lambda i:record[i+3])
 length=record[axis+3]
 if not cuts or length<12:
  return []
 pieces=[]
 for side in (-1,1):
  piece=record.copy()
  piece[axis]=round(record[axis]+side*length/4,2)
  piece[axis+3]=round(length/2-.04,2)
  pieces.extend(cut_for_passage(piece,zone,edges,cuts-1))
 return pieces

def adjoining_structure(zone, nodes):
 composition=section_composition(zone)
 stride=[7,9,7,12,15][composition]
 pieces=[]
 for k in range(4,80,stride):
  n=nodes[k]
  x,z=n['x'],n['z']
  ux,uz=np.array([x,z])/math.hypot(x,z)
  # Below the route's eye line, varying structural masses close gaps between the big forms.
  outside=composition in (0,2,4)
  offset=[5.3,5.7,6.0,6.8,7.4][composition]*(1 if outside else -1)
  sx,sy,sz=[(4.5,8.0,8.0),(3.0,10.0,6.5),(5.0,3.0,10.5),
            (3.2,10.5,5.8),(2.8,10.0,4.2)][composition]
  if abs(uz)>abs(ux):
   sx,sz=sz,sx
  top=n['y']-zone*100-1.1+(k//stride%3)*.66
  pieces.append([round(x+ux*offset,2),round(top-sy/2,2),
                 round(z+uz*offset,2),sx,sy,sz,0 if k//stride%3 else 1])
 return pieces

def summit(nodes):
 last,prev=nodes[-1],nodes[-2]
 direction=np.array([last['x']-prev['x'],last['z']-prev['z']])
 direction/=np.linalg.norm(direction)
 return {'id':'summit','x':round(last['x']+direction[0]*7.5,2),
         'z':round(last['z']+direction[1]*7.5,2),'y':len(nodes)*1.25,
         'sx':10,'sz':10,'ramp':False}

def course_radius(i,k,spec,heading):
 radius=23+5*math.sin(i*.025)+1.2*math.sin(i*.15)
 blend=math.sin(math.pi*k/79)**2
 radius+=blend*(spec['radius']-23)
 if spec['layout']==3:
  radius+=blend*(24/max(abs(math.cos(heading)),abs(math.sin(heading)))-24)
 elif spec['layout']==4:
  radius+=blend*3*math.sin(heading*3)
 elif spec['layout']==6:
  radius-=blend*3
 return radius


def paced_heading(i,k,spec,heading,previous,distance):
 low,high=heading,heading+.6
 for _ in range(24):
  mid=(low+high)/2
  radius=course_radius(i,k,spec,mid)
  trial=math.hypot(radius*math.cos(mid)-previous['x'],radius*math.sin(mid)-previous['z'])
  if trial<distance:
   low=mid
  else:
   high=mid
 return (low+high)/2


route=[];recipes=[];prefabs={};worldids=[];stats=[];compact=[];theta=0.;landmarks=WorldMesh(materials);architecture_export=[];alternate_export=[];branches=[]
for zone,spec in enumerate(sections):
 color=palette_at(zone);mesh=WorldMesh(materials);boxes=[];triangles=[];encoded=[]
 special,bonus=section_timing(zone,zone==len(sections)-1)
 for k in range(80):
  i=zone*80+k;y=i*design['rise'];color=palette_at(zone,k/79,1 if k%10==0 else 0)
  pace=special.get(k)
  if pace:
   theta=paced_heading(i,k,spec,theta,route[-1],pace[1])
  elif i:
   step=[3.3,3.4,3.6,3.5,3.4,3.4,3.25][spec['layout']]
   theta+=(step+spacing_bonus(zone,k,spec['layout'],bonus))/radius
  radius=course_radius(i,k,spec,theta)
  x=round(radius*math.cos(theta),2);z=round(radius*math.sin(theta),2)
  w=spec['width'];d=w
  if k%10==0:w=d=2.6
  elif spec['layout']==1:w=1.4;d=3.0
  elif spec['layout']==2:w=3.0;d=1.4
  elif spec['layout']==4:w=d=2.+.4*math.sin(k*.7)
  elif spec['layout']==6:w=d=1.8 if k%2 else 2.6
  # Give the player more room to land. Keep the ramp ends unchanged so the
  # first and last sloped pieces still join their platforms at the same height.
  if pace or k+1 in special:
   w=d=1.62 if (zone,k)==(9,61) else 1.68
  elif spec['layout']!=5 or not 15<=k<=29:
   w+=.20
   d+=.20
  w=round(w,2);d=round(d,2)
  # Wide ramp runs replace discrete islands, with visible landings at each end.
  mode=spec['layout']==5 and 16<=k<=28
  node={'id':i,'section':zone,'x':x,'y':y,'z':z,'sx':w,'sz':d,'ramp':mode}
  if pace:
   node['pace']=pace[0]
  route.append(node)
  encoded.append(','.join(str(round(v*100))for v in [x,z,w]+([d]if w!=d else [])))
  if not mode:
   rounded(mesh,[x,y-.25-zone*100,z],[w,.5,d],color)
   boxes.append(dict(x=x,y=y-.25,z=z,sx=round(w-2*design['bevel'],2),sy=.5,sz=round(d-2*design['bevel'],2)))
  if mode:
   prev=route[-2];start=[prev['x'],prev['y'],prev['z']];end=[x,y,z]
   if k==16:
    delta=np.array(end)-start;delta[1]=0;delta/=np.linalg.norm(delta);start=(np.array(start)+delta*max(prev['sx'],prev['sz'])*.5).tolist()
   # End at the near edge of the following landing to avoid a blocking riser.
   first=[start[0],start[1]-zone*100,start[2]];last=[end[0],end[1]-zone*100,end[2]]
   local=ramp(mesh,first,last,2.8,color)
   triangles.extend([[v+zone*100 if n%3==1 else v for n,v in enumerate(t)]for t in local])
  if spec['layout']==5 and k==29:
   prev=route[-2];start=np.array([prev['x'],prev['y'],prev['z']]);end=np.array([x,y,z]);v=end-start;v[1]=0;v/=np.linalg.norm(v);end-=v*max(w,d)*.5
   local=ramp(mesh,[start[0],start[1]-zone*100,start[2]],[end[0],end[1]-zone*100,end[2]],2.8,color)
   triangles.extend([[v+zone*100 if n%3==1 else v for n,v in enumerate(t)]for t in local])
 branch=alternate_path(zone,route[-80:],summit(route) if zone==len(sections)-1 else None)
 branches.append(branch)
 alternate=[]
 for n in branch[1:-1]:
  x,y,z,sx,sz,depth=(n[key] for key in ('x','y','z','sx','sz','depth'))
  y-=zone*100
  # Match nearby structural faces so the climb reads as part of the sculpture.
  tint=tuple(v*.88 for v in palette_at(zone,y/100,accent=0))
  art_rounded(mesh,[x,y-depth/2,z],[sx,depth,sz],tint,.035)
  boxes.append(dict(x=x,y=y-depth/2+zone*100,z=z,sx=sx-.06,sy=depth,sz=sz-.06))
  alternate.append(','.join(str(round(v*100)) for v in (x,z,y,sx,sz,depth)))
 alternate_export.append(';'.join(alternate))
 arch=architecture(zone)+adjoining_structure(zone,route[-80:])
 # Shape the gallery and its crosspieces around the actual jump envelopes.
 # The neighbouring landings and the summit only reach across from nearby.
 local_route=route[max(0,zone*80-4):]
 if zone==len(sections)-1:
  local_route=local_route+[branch[-1]]
 edges=list(zip(local_route,local_route[1:]))+list(zip(branch,branch[1:]))
 solids=[piece for record in arch for piece in cut_for_passage(record,zone,edges)]
 architecture_export.append(solids)
 for x,y,z,sx,sy,sz,c in solids:
  art_rounded(landmarks,[x,y+zone*100,z],[sx,sy,sz],palette_at(zone,accent=c),.18)
  boxes.append(dict(x=x,y=y+zone*100,z=z,sx=sx,sy=sy,sz=sz))
 info=mesh.save(MOD/f'models/section_{zone:02}.glb');stats.append(info)
 name=f'parkour.section_{zone:02}';worldids.append(name)
 prefabs[name]={'label':f'Parkour {zone+1}','world_model':f'models/section_{zone:02}.glb','parts':[{'shape':'box','size':[120,110,120],'offset':[0,50,0]}],'physics':{'type':'static','density':1,'friction':.8,'restitution':0,'colliders':[{'shape':'box','size':[.1,.1,.1],'offset':[90,-10,90]}]}}
 recipes.append({'id':f'section_{zone:02}','boxes':boxes,'triangles':triangles})
 compact.append(';'.join(encoded))
landmarks.save(MOD/'models/landmarks.glb')
name='parkour.landmarks';worldids.append(name)
prefabs[name]={'label':'Chromatic architecture','world_model':'models/landmarks.glb','parts':[{'shape':'box','size':[120,100,120],'offset':[0,50,0]}], 'physics':{'type':'static','density':1,'colliders':[{'shape':'box','size':[.1,.1,.1],'offset':[90,-10,90]}]}}
# Start/finish platforms have exact top elevations 0 and 2300 m.
mesh=WorldMesh(materials);base=[]
for x in [-32,32]:
 for z in [-32,32]:
  rounded(mesh,[x,-1,z],[64,2,64],(.38,.43,.52));base.append(dict(x=x,y=-1,z=z,sx=64,sy=2,sz=64))
finish=summit(route)
rounded(mesh,[finish['x'],finish['y']-.5,finish['z']],[10,1,10],(.95,.83,.4))
base.append(dict(x=finish['x'],y=finish['y']-.5,z=finish['z'],sx=10,sy=1,sz=10))
# The little chair faces the outer edge and leaves both approach lanes clear.
for dx,dy,dz,sx,sy,sz in [
 (0,.49,0,.53,.08,.53),(-.205,.225,-.205,.065,.45,.065),
 (.205,.225,-.205,.065,.45,.065),(-.205,.225,.205,.065,.45,.065),
 (.205,.225,.205,.065,.45,.065),(-.205,.72,.225,.065,.50,.065),
 (.205,.72,.225,.065,.50,.065),(0,.80,.225,.48,.1,.065),
 (0,.955,.225,.48,.105,.065)]:
 x=finish['x']+dx+2.45;z=finish['z']+dz+1.55;y=finish['y']+dy
 art_rounded(mesh,[x,y,z],[sx,sy,sz],(.65,.37,.19),.012)
 base.append(dict(x=x,y=y,z=z,sx=sx,sy=sy,sz=sz))
mesh.save(MOD/'models/ends.glb');name='parkour.ends';worldids.append(name)
prefabs[name]={'label':'Start and summit','world_model':'models/ends.glb','parts':[{'shape':'box','size':[128,1,128],'offset':[0,0,0]},{'shape':'box','size':[10,1,10],'offset':[finish['x'],finish['y'],finish['z']]}],'physics':{'type':'static','density':1,'friction':.8,'restitution':0,'colliders':[{'shape':'box','size':[.1,.1,.1],'offset':[90,-10,90]}]}}
for v in prefabs.values():v['material']='materials/soft_matte.json'
# split ends because GLB coordinates at summit still valid; renderer bounds include it.
recipes.append({'id':'ends','boxes':base,'triangles':[]})
for path,data in [('data/route.json',{'height':len(route)*1.25,'nodes':route,'finish':finish,'regions':recipes,'branches':branches}),('server/prefabs.json',prefabs),('models/metrics.json',stats)]:
 (MOD/path).write_text(json.dumps(data,separators=(',',':')),encoding='utf-8')
manifest={'id':'parkour','name':'NoContent: Parkour','version':'0.3.5','apiVersion':1,'dependencies':[],'clientEntry':'client/main.lua','content':worldids,'capabilities':['world_geometry','player_movement','ui_overlay','input_capture','session_files','materials','world_lighting'],'description':'2300 метров цвета, формы и свободного падения. Soft Matte.','settings':[{'id':'debug','label':'Отладочные переходы (помечает попытку тестовой)','type':'boolean','default':False}]}
manifest['settings'].append({'id':'art_style','label':'Soft Matte — авторский цвет','type':'boolean','default':True})
(MOD/'manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')
(MOD/'server/worlds.json').write_text(json.dumps([{'id':'ascent','name':'Parkour — 2300 метров','room':{'x':128,'y':128,'z':128,'ceiling':False,'sun_preset':1},'objects':[]}],ensure_ascii=False,indent=2),encoding='utf-8')
# Compact, editable generated export: Lua intentionally has no filesystem code loader.
header='local BEVEL='+str(design['bevel'])+'\n'
header+='local ENV='+str(design['environment']).replace("'",'').replace(': ','=').replace('True','true').replace('False','false')+'\n'
header+='local ENCODED='+ '{'+','.join(json.dumps(v)for v in compact)+'}\n'
header+='local FINISH={x='+str(finish['x'])+',y='+str(finish['y'])+',z='+str(finish['z'])+'}\n'
header+='local NAMES={'+','.join(json.dumps(s['name'],ensure_ascii=False)for s in sections)+'}\n'
arch_rows=[';'.join(','.join(str(round(value*100)) for value in row[:6])
                   for row in region) for region in architecture_export]
header+='local ARCH={'+','.join(json.dumps(row) for row in arch_rows)+'}\n'
header+='local ALT='+ '{'+','.join(json.dumps(v) for v in alternate_export)+'}\n'
header+='local ENDS={'+','.join('{'+','.join(str(b[k]) for k in ('x','y','z','sx','sy','sz'))+'}' for b in base)+'}\n'
header+='local LAYOUT={'+','.join(str(s['layout'])for s in sections)+'}\n'
(MOD/'client/main.lua').write_text(header+(ROOT/'tools/parkour_runtime.lua').read_text(encoding='utf-8'),encoding='utf-8')
assert (MOD/'client/main.lua').stat().st_size<=65536
print(json.dumps({'sections':len(sections),'steps':len(route),'height':finish['y'],'glb_bytes':sum(p.stat().st_size for p in (MOD/'models').glob('*.glb')),'lua_bytes':(MOD/'client/main.lua').stat().st_size}))
