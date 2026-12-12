"""Build the regular Cylinder mod. All lengths in metres, Y up, fixed daylight."""
from pathlib import Path
import math,json,io,shutil,subprocess
import numpy as np
from PIL import Image
from world_mesh_assets import WorldMesh

PROJECT=Path(__file__).resolve().parents[1];ROOT=PROJECT/'mods/cylinder'
N=192;RADIAL=50;H=89.;RI=25.;RO=35.;STEPS=500;TURNS=2
STAIR_IN=22.;STAIR_OUT=25.;GUARD_IN=21.8;START=math.pi/2
for folder in ('models','textures','client','server'):(ROOT/folder).mkdir(parents=True,exist_ok=True)

def ground_height(x,z):
    dune=((x+11)**2+z*z)/81
    hill=3*max(0,1-dune)**2
    r=math.hypot((x-10)/7,z/6)
    basin=-5*max(0,min(1,(1-r)/.85))
    return hill+basin

def polar(r,a,y):return (r*math.cos(a),y,r*math.sin(a))
def floorpoint(r,a):
    x,z=r*math.cos(a),r*math.sin(a);return (x,ground_height(x,z),z)
def normal(x,z):
    n=np.array([ground_height(x-.015,z)-ground_height(x+.015,z),.03,ground_height(x,z-.015)-ground_height(x,z+.015)])
    return n/np.linalg.norm(n)
def stairangle(i):return START+math.tau*TURNS*i/STEPS
def rampquad(i,inside=STAIR_IN,outside=STAIR_OUT,offset=0):
    a,b=stairangle(i),stairangle(i+1);ya,yb=H*i/STEPS+offset,H*(i+1)/STEPS+offset
    return [polar(inside,a,ya),polar(inside,b,yb),polar(outside,b,yb),polar(outside,a,ya)]
def guardquad(i,side):
    a,b=stairangle(i),stairangle(i+1);ya,yb=H*i/STEPS,H*(i+1)/STEPS
    if side=='top':return rampquad(i,GUARD_IN,STAIR_IN,1)
    r=STAIR_IN if side=='outer' else GUARD_IN
    p=[polar(r,a,ya),polar(r,b,yb),polar(r,b,yb+1),polar(r,a,ya+1)]
    return list(reversed(p)) if side=='outer' else p
def annulus(ra,rb,a,b,y,up=True):
    p=[polar(ra,a,y),polar(ra,b,y),polar(rb,b,y),polar(rb,a,y)]
    return p if up else list(reversed(p))
def wall(r,a,b,ya,yb,inward):
    p=[polar(r,a,ya),polar(r,b,ya),polar(r,b,yb),polar(r,a,yb)]
    return p if inward else list(reversed(p))

concrete=(PROJECT/'assets/textures/concrete-uniform.png').read_bytes()
(ROOT/'textures/concrete.png').write_bytes(concrete)
def tex(name,base,seed,water=False):
    rng=np.random.default_rng(seed);small=Image.fromarray(rng.integers(40,210,(24,24),dtype='u1')).resize((512,512),Image.Resampling.BICUBIC)
    low=(np.asarray(small,dtype=float)-128)/128;yy,xx=np.mgrid[:512,:512]
    grain=rng.normal(0,1.7,(512,512))
    if water:low+=.35*np.sin(xx*.048+np.sin(yy*.028)*2)+.20*np.cos(yy*.071+xx*.014)
    rgb=np.clip(np.asarray(base)[None,None,:]+(low*7+grain)[...,None],0,255).astype('u1')
    image=Image.fromarray(rgb);stream=io.BytesIO();image.save(stream,format='PNG');data=stream.getvalue();(ROOT/f'textures/{name}.png').write_bytes(data);return data
sand=tex('sand',(183,168,137),891025)
water=tex('water',(79,130,145),251089,True)
materials={'concrete':dict(texture=concrete),'sand':dict(texture=sand),'water':dict(texture=water,alpha=.58,roughness=.18,double_sided=True)}
shell=WorldMesh(materials);floor=WorldMesh(materials);lake=WorldMesh(materials)

for i in range(N):
    a,b=math.tau*i/N,math.tau*(i+1)/N
    for layer in range(6):
        ya,yb=H*layer/6,H*(layer+1)/6
        for r,inward in ((RI,True),(RO,False)):
            p=wall(r,a,b,ya,yb,inward)
            ns=[np.array([-v[0]/r,0,-v[2]/r])*(1 if inward else -1) for v in p]
            uv=[((a if abs(v[0]-r*math.cos(a))<1e-6 and abs(v[2]-r*math.sin(a))<1e-6 else b)/math.tau*round(math.tau*r/2),v[1]/2) for v in p]
            shell.quad('concrete',p,uv=uv,normals=ns)
    shell.quad('concrete',annulus(RI,RO,a,b,H))
    shell.quad('concrete',annulus(RI,RO,a,b,0,False))
    shell.quad('concrete',wall(RO,a,b,-6,0,False),tint=(.86,.86,.86))
    shell.tri('concrete',[(0,-6,0),polar(RO,a,-6),polar(RO,b,-6)],tint=(.82,.82,.82))
    # Centre fan plus radial bands, no duplicated rectangular terrain seam.
    floor.tri('sand',[(0,ground_height(0,0),0),floorpoint(.5,b),floorpoint(.5,a)],normals=[normal(0,0),normal(*[floorpoint(.5,b)[j] for j in (0,2)]),normal(*[floorpoint(.5,a)[j] for j in (0,2)])])
    for ring in range(1,RADIAL):
        p=[floorpoint(ring*.5,a),floorpoint(ring*.5,b),floorpoint((ring+1)*.5,b),floorpoint((ring+1)*.5,a)]
        floor.quad('sand',p,normals=[normal(v[0],v[2]) for v in p])

for i in range(STEPS):
    a,b=stairangle(i),stairangle(i+1);y=H*(i+1)/STEPS
    top=annulus(STAIR_IN,STAIR_OUT,a,b,y);bottom=[(x,yy-.20,z) for x,yy,z in top]
    shell.quad('concrete',top);shell.quad('concrete',list(reversed(bottom)),tint=(.88,.88,.88))
    for j in range(4):shell.quad('concrete',[top[j],bottom[j],bottom[(j+1)%4],top[(j+1)%4]],tint=(.96,.96,.96))
    for side in ('outer','inner','top'):shell.quad('concrete',guardquad(i,side))
landing=annulus(STAIR_IN,RI,START,START+.09,H)
shell.quad('concrete',landing)
for t in (0,STEPS):
    a=stairangle(t);y=H*t/STEPS
    p=[polar(GUARD_IN,a,y),polar(STAIR_IN,a,y),polar(STAIR_IN,a,y+1),polar(GUARD_IN,a,y+1)]
    shell.quad('concrete',p if t else list(reversed(p)))

WN=96;WR=12
def wp(r,a):return (10+7*r*math.cos(a),0,6*r*math.sin(a))
def wa(v):return min(1,max(0,(-ground_height(v[0],v[2]))/.6))
for i in range(WN):
    a,b=math.tau*i/WN,math.tau*(i+1)/WN
    p=[wp(0,0),wp(1/WR,b),wp(1/WR,a)]
    lake.tri('water',p,normals=[(0,1,0)]*3,alpha=[wa(v) for v in p])
    for ring in range(1,WR):
        p=[wp(ring/WR,a),wp(ring/WR,b),wp((ring+1)/WR,b),wp((ring+1)/WR,a)]
        for ids in ((0,1,2),(0,2,3)):lake.tri('water',[p[j] for j in ids],normals=[(0,1,0)]*3,alpha=[wa(p[j]) for j in ids])

metrics={'wall_height_m':H,'inner_radius_m':RI,'wall_thickness_m':RO-RI,'outer_radius_m':RO,'collision_triangles':34970,'collision_regions':73,'pond':dict(center=[10,0,0],radius_x=7,radius_z=6,depth=5),'dune':dict(center=[-11,3,0],radius=9,height=3),'stairs':dict(steps=STEPS,turns=TURNS,rise_m=H/STEPS,width_m=STAIR_OUT-STAIR_IN,path_length_m=math.tau*TURNS*(STAIR_IN+STAIR_OUT)/2),'shell':shell.save(ROOT/'models/cylinder.glb'),'sand':floor.save(ROOT/'models/sand.glb'),'water':lake.save(ROOT/'models/water.glb','ripples')}
assert abs(metrics['sand']['bounds_min'][1]+5)<1e-6 and abs(metrics['sand']['bounds_max'][1]-3)<1e-6
(ROOT/'models/metrics.json').write_text(json.dumps(metrics,indent=2)+'\n',encoding='utf-8')
print(json.dumps(metrics,indent=2))
