"""Build authored weapons and actual arms extracted from the user-supplied V1 glTF."""
import json, math, base64, struct, io
from PIL import Image
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]/'mods'/'ultrakill'
STEEL=(.24,.28,.32); DARK=(.075,.085,.10); SILVER=(.48,.54,.59)
BLUE=(.13,.27,.43); CYAN=(.05,.85,.95); COPPER=(.53,.29,.14)
def add(a,b):return tuple(x+y for x,y in zip(a,b))
def mul(a,s):return tuple(x*s for x in a)
def sub(a,b):return add(a,mul(b,-1))
def cross(a,b):return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def unit(a):return mul(a,1/max(1e-8,math.sqrt(sum(x*x for x in a))))
class Mesh:
    def __init__(self):self.v=[]
    def tri(self,a,b,c,color,glow=False):
        n=unit(cross(sub(b,a),sub(c,a)))
        # Authored, soft metal shading: a readable stylised model even in the dark room.
        light=1 if glow else .57+.33*abs(n[1])+.13*max(0,n[0])+.08*max(0,-n[2])
        rgb=[round(min(1,max(0,x*light))**2.2,5) for x in color]
        for p in (a,b,c):self.v.append([round(x,5) for x in p]+rgb)
    def quad(self,a,b,c,d,color,glow=False):self.tri(a,b,c,color,glow);self.tri(a,c,d,color,glow)
    def profile(self,points,width,color,x=0):
        zc=sum(p[0] for p in points)/len(points);yc=sum(p[1] for p in points)/len(points)
        rings=[];bevel=min(width*.18,.008)
        for xx,scale in ((-width/2,.9),(-width/2+bevel,1),(width/2-bevel,1),(width/2,.9)):
            rings.append([(x+xx,yc+(y-yc)*scale,zc+(z-zc)*scale) for z,y in points])
        for j in range(3):
            for i in range(len(points)):self.quad(rings[j][i],rings[j][(i+1)%len(points)],rings[j+1][(i+1)%len(points)],rings[j+1][i],color)
        for ring in (rings[0],rings[-1]):
            center=tuple(sum(p[k] for p in ring)/len(ring) for k in range(3))
            for i in range(len(ring)):self.tri(center,ring[i],ring[(i+1)%len(ring)],color)
    def cylinder(self,a,b,r,color,r2=None,n=12,glow=False):
        r2=r if r2 is None else r2;axis=unit(sub(b,a));side=unit(cross(axis,(0,1,0) if abs(axis[1])<.9 else (1,0,0)));up=cross(axis,side)
        rings=[]
        for p,radius in ((a,r),(b,r2)):
            rings.append([add(p,add(mul(side,math.cos(i*math.tau/n)*radius),mul(up,math.sin(i*math.tau/n)*radius))) for i in range(n)])
        for i in range(n):
            j=(i+1)%n;self.quad(rings[0][i],rings[0][j],rings[1][j],rings[1][i],color,glow)
            self.tri(a,rings[0][j],rings[0][i],color,glow);self.tri(b,rings[1][i],rings[1][j],color,glow)
    def tube(self,x,y,z0,z1,r,color,n=16):
        self.cylinder((x,y,z0),(x,y,z1),r,color,n=n)
        # Recessed black bore and bright machined rim, visible on both ends.
        for z in (z0-.0005,z1+.0005):
            self.cylinder((x,y,z-.0003),(x,y,z+.0003),r*.72,DARK,n=n)
        for z in (z0,z1):
            for i in range(n):
                a=i*math.tau/n;b=(i+1)*math.tau/n
                pts=[(x+math.cos(t)*radius,y+math.sin(t)*radius,z) for t,radius in ((a,r),(b,r),(b,r*.76),(a,r*.76))]
                self.quad(*pts,SILVER)
    def box(self,c,s,color):
        x,y,z=c;w,h,d=s;self.profile([(z-d/2,y-h/2),(z+d/2,y-h/2),(z+d/2,y+h/2),(z-d/2,y+h/2)],w,color,x)
    def arm(self,left=False,support=0):
        # Real forearm, palm and fingers cut from the supplied V1 mesh, not a proxy.
        source=Path(__file__).resolve().parents[1]/'art/v1-reference/source/model.gltf'
        d=json.loads(source.read_text());data=base64.b64decode(d['buffers'][0]['uri'].split(',')[1])
        def acc(i):
            a=d['accessors'][i];v=d['bufferViews'][a['bufferView']]
            n={'SCALAR':1,'VEC2':2,'VEC3':3}[a['type']];f={5126:'f',5123:'H',5125:'I'}[a['componentType']]
            return [struct.unpack_from('<'+f*n,data,v.get('byteOffset',0)+a.get('byteOffset',0)+j*v.get('byteStride',struct.calcsize(f)*n)) for j in range(a['count'])]
        p=d['meshes'][0]['primitives'][0];pos=acc(p['attributes']['POSITION']);uv=acc(p['attributes']['TEXCOORD_0']);ids=[x[0] for x in acc(p['indices'])]
        texture=Image.open(io.BytesIO(base64.b64decode(d['images'][0]['uri'].split(',')[1]))).convert('RGB')
        def pose(v):
            x,y,z=v;t=z+.81
            # Bend the original dangling fingers around the grip, retaining every mesh surface.
            if left and t>.035:
                # Close the separated source finger strips into a compact striking fist.
                t=.035+(t-.035)*.22;y=max(-.025,min(.04,y))
            elif t>.085:
                u=t-.085;t=.085+u*.25;y-=u*.70
            if left:return (-(x+.198)*1.25+.43,-.08+t*.65-y*.60,.02+t*.95+y*.50)
            return (-(x-.198)*1.25-.008+min(0,t)*.65,-.17+t*.65-y*.60,-.11+t*.95+y*.50)
        def emit(vs,ts,depth):
            if depth:
                ab=mul(add(vs[0],vs[1]),.5);bc=mul(add(vs[1],vs[2]),.5);ca=mul(add(vs[2],vs[0]),.5)
                ta=mul(add(ts[0],ts[1]),.5);tb=mul(add(ts[1],ts[2]),.5);tc=mul(add(ts[2],ts[0]),.5)
                for vv,tt in [((vs[0],ab,ca),(ts[0],ta,tc)),((ab,vs[1],bc),(ta,ts[1],tb)),((ca,bc,vs[2]),(tc,tb,ts[2])),((ab,bc,ca),(ta,tb,tc))]:emit(vv,tt,depth-1)
            else:
                u=sum(t[0] for t in ts)/3;v=sum(t[1] for t in ts)/3
                c=texture.getpixel((int(u*texture.width)%texture.width,int(v*texture.height)%texture.height))
                self.tri(*[pose(v) for v in vs],tuple(min(1,x/255*1.2) for x in c))
        for j in range(0,len(ids),3):
            ii=ids[j:j+3];vs=[pos[i] for i in ii]
            if all((v[0]<-.145 if left else v[0]>.145) and -1.12<v[2]<-.60 for v in vs):emit(vs,[uv[i] for i in ii],2)
    def save(self,name):
        assert len(self.v)<=24000,(name,len(self.v))
        (ROOT/'models').mkdir(exist_ok=True)
        (ROOT/'models'/f'{name}.json').write_text(json.dumps(self.v,separators=(',',':')),encoding='utf8')
        print(name,len(self.v)//3,'triangles')
def revolver():
    m=Mesh();m.arm()
    # Angled palm grip, stepped receiver and long octagonal Piercer shroud.
    m.profile([(-.16,-.23),(-.065,-.21),(-.015,-.055),(-.085,-.045)],.066,(.21,.19,.19))
    m.profile([(-.15,-.015),(-.08,.068),(.045,.073),(.10,.01),(.05,-.04),(-.12,-.04)],.094,DARK)
    m.profile([(.06,-.027),(.38,-.023),(.42,.012),(.41,.075),(.08,.08),(.045,.04)],.085,STEEL)
    m.tube(0,.026,.085,.43,.026,SILVER)
    m.cylinder((0,.015,-.12),(0,.015,.015),.063,STEEL,n=16)
    for i in range(6):
        a=i*math.tau/6;x=math.cos(a)*.039;y=.015+math.sin(a)*.039
        m.cylinder((x,y,-.122),(x,y,-.125),.012,DARK,n=8)
    for z in (.17,.22,.28):m.box((.044,.035,z),(.004,.025,.022),CYAN)
    m.box((0,.088,.34),(.013,.018,.025),DARK);m.box((0,.089,.06),(.04,.014,.025),DARK)
    for z,y in ((-.06,-.07),(.008,-.105),(-.05,-.13)):
        m.cylinder((-.025,y,z),(.025,y,z),.009,DARK,n=8)
    m.cylinder((0,-.05,-.07),(0,-.11,-.015),.006,STEEL,n=8)
    m.cylinder((0,-.11,-.015),(0,-.125,-.07),.006,STEEL,n=8)
    for y in (-.10,-.13,-.16,-.19):m.box((.035,y,-.11),(.003,.006,.042),DARK)
    # Chamber flutes, screws, top rail, rear illuminated charge display and grip inlays.
    for i in range(6):
        a=i*math.tau/6;x=math.cos(a)*.061;y=.015+math.sin(a)*.061
        m.cylinder((x,y,-.10),(x,y,-.015),.005,DARK,n=6)
    for x in (-.049,.049):
        for z in (-.105,.065,.31):m.cylinder((x,.023,z),(x*1.04,.023,z),.006,SILVER,n=8)
        m.box((x,.064,.23),(.004,.006,.22),DARK)
    m.box((0,.069,-.115),(.063,.008,.064),DARK)
    for z in (-.136,-.120,-.104):m.box((0,.075,z),(.035,.003,.009),CYAN)
    m.profile([(-.17,.02),(-.18,.075),(-.16,.09),(-.13,.035)],.019,STEEL)
    m.save('revolver');m.arm(True);m.save('revolver_punch')
def shotgun():
    m=Mesh();m.arm()
    m.profile([(-.17,-.04),(-.11,.06),(.05,.065),(.11,.015),(.075,-.055),(-.1,-.07)],.13,STEEL)
    m.profile([(-.16,-.23),(-.065,-.21),(-.02,-.055),(-.09,-.05)],.07,DARK)
    for x in (-.039,.039):
        m.tube(x,.028,.04,.43,.031,SILVER)
        for z in (.08,.29,.39):m.cylinder((x,.028,z-.009),(x,.028,z+.009),.034,STEEL,n=12)
    m.box((0,-.025,.22),(.105,.039,.20),DARK)
    for z in (.14,.17,.20,.23,.26,.29):m.box((0,-.045,z),(.11,.008,.009),STEEL)
    m.box((0,.074,-.03),(.024,.014,.11),DARK)
    m.box((.067,.012,-.06),(.012,.03,.045),(.62,.25,.18))
    for x in (-.069,.069):m.cylinder((x,-.005,-.02),(x+(.003 if x>0 else -.003),-.005,-.02),.014,SILVER,n=10)
    for x in (-.07,.07):
        m.cylinder((x,.018,-.105),(x,.018,.01),.008,SILVER,n=8)
        for z in (-.09,-.045,0):m.cylinder((x,-.025,z),(x*1.04,-.025,z),.005,DARK,n=8)
    m.box((0,.083,-.09),(.06,.009,.045),DARK)
    m.box((0,.089,-.09),(.038,.003,.025),CYAN)
    for z in (.10,.32):m.box((0,.062,z),(.12,.014,.02),STEEL)
    m.save('shotgun');m.arm(True);m.save('shotgun_punch')
def railgun():
    m=Mesh();m.arm()
    m.profile([(-.18,-.055),(-.14,.085),(.04,.10),(.11,.03),(.08,-.07)],.15,BLUE)
    m.profile([(-.14,-.23),(-.055,-.2),(-.01,-.06),(-.09,-.055)],.073,DARK)
    m.tube(0,.023,.04,.46,.043,DARK)
    for z in (.09,.16,.23,.30,.37):
        m.cylinder((0,.023,z-.007),(0,.023,z+.007),.072,BLUE,n=12)
        for a in range(0,360,60):
            t=math.radians(a);m.box((math.cos(t)*.066,.023+math.sin(t)*.066,z),(.016,.018,.015),CYAN)
    for x in (-.065,.065):m.box((x,.034,.27),(.016,.024,.4),STEEL)
    for i in range(4):
        x=-.041+i*.027;m.cylinder((x,.088,-.10),(x,.093,.035),.007,COPPER,n=6)
    m.cylinder((0,.023,-.185),(0,.023,-.19),.055,STEEL,n=12)
    m.cylinder((0,.023,-.192),(0,.023,-.195),.037,CYAN,n=12,glow=True)
    for x in (-.084,.084):
        m.cylinder((x,-.02,-.12),(x,-.02,.07),.009,COPPER,n=8)
        for z in (-.09,-.035,.02):m.cylinder((x,.04,z),(x*1.05,.04,z),.006,SILVER,n=8)
    for z in (.12,.19,.26,.33):m.box((0,.101,z),(.026,.012,.018),DARK)
    m.box((0,.112,-.025),(.075,.009,.08),DARK)
    for z in (-.05,-.026,-.002):m.box((0,.119,z),(.045,.003,.013),CYAN)
    m.save('railgun');m.arm(True);m.save('railgun_punch')
if __name__=='__main__':
    revolver();shotgun();railgun()
    path=ROOT/'server'/'prefabs.json';recipes=json.loads(path.read_text(encoding='utf-8-sig'))
    for name in ('revolver','shotgun','railgun','revolver_punch','shotgun_punch','railgun_punch'):
        recipes['ultrakill.'+name]={'label':name,'parts':[{'shape':'box','size':[.1,.1,.2],'color':[.2,.25,.3]}],'view_mesh':'models/'+name+'.json','physics':{'type':'kinematic','mass':.1}}
    path.write_text(json.dumps(recipes,indent=2),encoding='utf8')
