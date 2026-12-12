"""Build detailed metal projectile shells; leave collision and gameplay data unchanged."""
from pathlib import Path
import math,sys
sys.path.insert(0,str(Path(__file__).parent))
from export_ultrakill_viewmodels import GLB
ROOT=Path(__file__).resolve().parents[1]/'mods/ultrakill'
TAU=math.tau

def linear(x):return x/12.92 if x<=.04045 else ((x+.055)/1.055)**2.4

def build(boosted):
 g=GLB();g.doc['asset']['generator']='NoContent detailed pellet authoring'
 g.doc['materials'].append({'name':'Machined steel / brass','doubleSided':False,'pbrMetallicRoughness':{'baseColorFactor':[1,1,1,1],'metallicFactor':0,'roughnessFactor':1},'extensions':{'KHR_materials_unlit':{}}})
 pos=[];norm=[];col=[]
 light=(-.45,.65,-.61)
 def point(lat,lon,r=.078):return (r*math.sin(lat)*math.cos(lon),r*math.sin(lat)*math.sin(lon),r*math.cos(lat))
 def tri(a,b,c,color):
  u=[b[i]-a[i] for i in range(3)];v=[c[i]-a[i] for i in range(3)];n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];length=math.sqrt(sum(x*x for x in n))
  if length<1e-12:return
  n=[x/length for x in n]
  center=[(a[i]+b[i]+c[i])/3 for i in range(3)]
  if sum(center[i]*n[i] for i in range(3))<0:b,c=c,b;n=[-x for x in n]
  diffuse=max(0,sum(n[i]*light[i] for i in range(3)));shine=max(0,sum(n[i]*light[i] for i in range(3)))**16*.18
  rgb=[linear(min(1,x*(.50+.50*diffuse)+shine)) for x in color]
  pos.extend([a,b,c]);norm.extend([n]*3);col.extend([rgb+[1]]*3)
 def quad(a,b,c,d,color):tri(a,b,c,color);tri(a,c,d,color)
 # Dark continuous substrate visible in the machined seams.
 for j in range(12):
  for i in range(24):
   a,b=j*math.pi/12,(j+1)*math.pi/12;c,d=i*TAU/24,(i+1)*TAU/24
   quad(point(a,c,.074),point(b,c,.074),point(b,d,.074),point(a,d,.074),(.17,.19,.22))
 # Individual steel panels with open bevel lines and alternating brushed faces.
 for j in range(1,11):
  for i in range(24):
   a,b=(j+.055)*math.pi/12,(j+1-.055)*math.pi/12;c,d=(i+.055)*TAU/24,(i+1-.055)*TAU/24
   shift=((i*7+j*11)%9-4)*.006;steel=(.61+shift,.65+shift,.69+shift)
   quad(point(a,c),point(b,c),point(b,d),point(a,d),steel)
 def torus(z,r,tube,color):
  for i in range(24):
   for j in range(6):
    def v(a,b):return ((r+tube*math.cos(b))*math.cos(a),(r+tube*math.cos(b))*math.sin(a),z+tube*math.sin(b))
    a,b=i*TAU/24,(i+1)*TAU/24;c,d=j*TAU/6,(j+1)*TAU/6
    quad(v(a,c),v(b,c),v(b,d),v(a,d),color)
 torus(0,.078,.004,(.27,.30,.33))
 for z in [-.028,.028]:torus(z,math.sqrt(.078**2-z*z),.0028,(.78,.55,.25))
 # Etched pole caps and concentric retaining lips, visible from either side.
 for sign in [-1,1]:
  torus(sign*.073,.022,.003,(.38,.42,.46))
  torus(sign*.078,.014,.002,(.88,.65,.31))
  for i in range(24):
   a,b=i*TAU/24,(i+1)*TAU/24
   tri((0,0,sign*.079),(.020*math.cos(a),.020*math.sin(a),sign*.075),(.020*math.cos(b),.020*math.sin(b),sign*.075),(.26,.29,.33))
 primitive={'attributes':{'POSITION':g.accessor(pos),'NORMAL':g.accessor(norm),'COLOR_0':g.accessor(col,'VEC4')},'indices':g.accessor(list(range(len(pos))),'SCALAR','<u2'),'material':0}
 g.doc['meshes'].append({'name':'Segmented steel shell / retaining rings / recessed caps','primitives':[primitive]})
 g.doc['nodes'].append({'name':'Detailed shot pellet','mesh':0});g.doc['scenes'][0]['nodes']=[0]
 # Only the small recessed centres glow; the shell is never solid yellow.
 material=g.material(ROOT/'textures/shotgun-pellet-yellow.png')
 if boosted:g.doc['materials'][material]['pbrMetallicRoughness']['baseColorFactor']=[1,.25,.025,1]
 centers=[]
 for sign in [-1,1]:
  for i in range(16):
   a,b=i*TAU/16,(i+1)*TAU/16
   pts=[(0,0,sign*.0805),(.008*math.cos(a),.008*math.sin(a),sign*.0805),(.008*math.cos(b),.008*math.sin(b),sign*.0805)]
   if sign<0:pts.reverse()
   centers+=pts
 g.doc['meshes'].append({'name':'Recessed warm charge cores','primitives':[{'attributes':{'POSITION':g.accessor(centers),'TEXCOORD_0':g.accessor([[.5,.5]]*len(centers),'VEC2')},'indices':g.accessor(list(range(len(centers))),'SCALAR','<u2'),'material':material}]})
 g.doc['nodes'].append({'name':'Charge core','mesh':1});g.doc['scenes'][0]['nodes'].append(1)
 if boosted:
  # Short, narrow glow behind the shell replaces the old oversized crossed glow.
  m=g.material(ROOT/'textures/shotgun-pellet-charge.png');g.doc['materials'][m]['alphaMode']='BLEND';g.doc['materials'][m]['pbrMetallicRoughness']['baseColorFactor']=[1,.18,.015,.45]
  for axis in [0,1]:
   v=[[-.020,0,-.08],[.020,0,-.08],[.008,0,-.20],[-.008,0,-.20]] if axis==0 else [[0,-.020,-.08],[0,.020,-.08],[0,.008,-.20],[0,-.008,-.20]]
   g.doc['meshes'].append({'name':'Boost trail','primitives':[{'attributes':{'POSITION':g.accessor(v),'TEXCOORD_0':g.accessor([[0,1],[1,1],[1,0],[0,0]],'VEC2')},'indices':g.accessor([0,1,2,0,2,3],'SCALAR','<u2'),'material':m}]})
   g.doc['nodes'].append({'name':'Boost trail','mesh':len(g.doc['meshes'])-1});g.doc['scenes'][0]['nodes'].append(len(g.doc['nodes'])-1)
 out=ROOT/'models'/('pellet-boosted.glb' if boosted else 'pellet.glb');g.save(out)
 print(out.name,len(pos)//3+len(centers)//3,'triangles',out.stat().st_size,'bytes')
if __name__=='__main__':
 for boosted in [False,True]:build(boosted)
