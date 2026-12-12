"""One-time migration of the v0.1 builder; retained for review of source changes."""
from pathlib import Path
import json
root=Path(__file__).resolve().parents[1]
p=root/'tools/build_parkour.py';s=p.read_text(encoding='utf-8')
s=s.replace('from world_mesh_assets import WorldMesh','from parkour_art import MatteMesh as WorldMesh, rounded as art_rounded, palette_at, architecture, ring')
start=s.index('def rounded(');end=s.index('def ramp(',start)
s=s[:start]+'''def rounded(mesh,center,size,color):
 art_rounded(mesh,center,size,color,design['bevel'])
'''+s[end:]
s=s.replace('theta=0.','theta=0.;landmarks=WorldMesh(materials);architecture_export=[]')
s=s.replace("color=tuple(int(spec['color'][i:i+2],16)/255 for i in [1,3,5]);mesh=WorldMesh(materials)","color=palette_at(zone);mesh=WorldMesh(materials)")
s=s.replace("i=zone*80+k;y=i*design['rise']","i=zone*80+k;y=i*design['rise'];color=palette_at(zone,k/79,1 if k%10==0 else 0)")
start=s.index(' # Monuments live');end=s.index(' # A recognisable portal',start)
s=s[:start]+''' # Large architecture is a single persistent distant mesh. Its collisions
 # use the very same recipe; no unseen boxes or streamed-away monuments.
 solids=architecture(zone);architecture_export.append(solids)
 for x,y,z,sx,sy,sz,c in solids:
  art_rounded(landmarks,[x,y+zone*100,z],[sx,sy,sz],palette_at(zone,accent=c),.18)
  boxes.append(dict(x=x,y=y+zone*100,z=z,sx=sx,sy=sy,sz=sz))
 ring(landmarks,zone*100+76,zone,triangles)
'''+s[end:]
start=s.index(' # Solid architectural core');end=s.index(' info=mesh.save',start)
s=s[:start]+s[end:]
s=s.replace("recipes.append({'id':f'section_{zone:02}','boxes':boxes,'triangles':triangles})","recipes.append({'id':f'section_{zone:02}','boxes':boxes,'triangles':triangles})")
at=s.index('# Start/finish')
s=s[:at]+'''landmarks.save(MOD/'models/landmarks.glb')
name='parkour.landmarks';worldids.append(name)
prefabs[name]={'label':'Chromatic architecture','world_model':'models/landmarks.glb','parts':[{'shape':'box','size':[120,100,120],'offset':[0,50,0]}], 'physics':{'type':'static','density':1,'colliders':[{'shape':'box','size':[.1,.1,.1],'offset':[90,-10,90]}]}}
'''+s[at:]
s=s.replace("# split ends because", "for v in prefabs.values():v['material']='materials/soft_matte.json'\n# split ends because")
s=s.replace("'version':'0.1.0'","'version':'0.2.0'")
s=s.replace("'input_capture','session_files'","'input_capture','session_files','materials','world_lighting'")
s=s.replace("'description':'Вертикальное восхождение на 2300 м. Экспериментальная основа маршрута.'","'description':'2300 метров цвета, формы и свободного падения. Soft Matte.'")
s=s.replace("'default':False}]} ","'default':False}]} ") # retained debug setting
s=s.replace("(MOD/'manifest.json').write_text", "manifest['settings'].append({'id':'art_style','label':'Soft Matte — авторский цвет','type':'boolean','default':True})\n(MOD/'manifest.json').write_text")
s=s.replace("header+='local LAYOUT=", "header+='local ARCH={'+','.join('{'+','.join('{'+','.join(str(v)for v in row)+'}'for row in rows)+'}'for rows in architecture_export)+'}\\n'\nheader+='local LAYOUT=")
p.write_text(s,encoding='utf-8')
p=root/'tools/parkour_runtime.lua';s=p.read_text(encoding='utf-8')
s=s.replace('local nodes,objects={},{}', '''local artStyle=nc.settings.get('art_style')~=false
assert(nc.materials.register{id='parkour:soft_matte',version=1,
 visual={base_color={1,1,1},roughness=.97,metallic=0,
 surface_resource=artStyle and 'materials/soft_matte.json' or 'materials/plain_matte.json'}})
local nodes,objects={},{}''')
s=s.replace('objects[name]=assert(nc.spawn(name,0,y,0)) end','objects[name]=assert(nc.spawn(name,0,y,0));assert(nc.entity.set_material(objects[name],\'parkour:soft_matte\')) end')
s=s.replace('objects[e.data.prefab_id]=e.entity end',"objects[e.data.prefab_id]=e.entity;assert(nc.entity.set_material(e.entity,'parkour:soft_matte')) end")
start=s.index(' for j=0,2 do');end=s.index(' local n=nodes[(zone-1)*80+1]',start)
s=s[:start]+''' for _,r in ipairs(ARCH[zone])do boxes[#boxes+1]=box(r[1],(zone-1)*100+r[2],r[3],r[4],r[5],r[6])end
 local y=(zone-1)*100+76
 local function point(r,a,h)return{r*math.cos(a),h,r*math.sin(a)}end
 local function triangle(a,b,c)
  local t={};for _,p in ipairs({a,b,c})do for _,v in ipairs(p)do t[#t+1]=math.floor(v*100000+.5)/100000 end end
  triangles[#triangles+1]=t
 end
 for k=0,23 do
  local a,b=k*math.pi/12,(k+1)*math.pi/12
  local p={point(43,a,y),point(43,b,y),point(47,b,y),point(47,a,y)}
  local low={};for i=1,4 do low[i]={p[i][1],y-1.6,p[i][3]}end
  for _,f in ipairs({p,{low[4],low[3],low[2],low[1]}, {p[2],p[1],low[1],low[2]}, {p[4],p[3],low[3],low[4]}})do
   triangle(f[1],f[2],f[3]);triangle(f[1],f[3],f[4])
  end
 end
'''+s[end:]
s=s.replace(' boxes[#boxes+1]=box(0,(zone-1)*100+29,0,12+(zone-1)%3*2,58,14+(zone-1)%2*2)\n','')
s=s.replace("ensureModel('parkour.ends',0)","ensureModel('parkour.ends',0);ensureModel('parkour.landmarks',0)")
s=s.replace('assert(nc.world.set_environment(ENV))','''assert(nc.world.set_environment(ENV))
  assert(nc.lighting.set_profile{experimental_version=0,units='legacy',ambient=.34,
   ambient_r=.92,ambient_g=.96,ambient_b=1, sun_intensity=.78,sun_r=1,sun_g=1,sun_b=1,
   fog=true,fog_r=.60,fog_g=.74,fog_b=.91,fog_start=220,fog_end=2600,hdr=false})''')
p.write_text(s,encoding='utf-8')
p=root/'mods/parkour/data/design.json';d=json.loads(p.read_text(encoding='utf-8'));d['roughness']=.97;d['environment'].update(view_distance=3200,shadow_follow_radius=96);d['art_version']=2
p.write_text(json.dumps(d,ensure_ascii=False,indent=2),encoding='utf-8')
