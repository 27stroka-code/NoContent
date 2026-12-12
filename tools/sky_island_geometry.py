"""Natural silhouettes with restrained game materials; no photographic turf."""
import math,random
import numpy as np

RECTS=[(-18.5,18.5,-12,-2),(-18.5,-8.5,-2,12)]
TREE_MAIN_BRANCHES=11
TREE_SECONDARY_BRANCHES=5
TREE_TWIGS=3
TREE_LEAVES=19000
TREE_CROWN_SPREAD=1.8
def height(x,z):
    # Broad low rises, with level tree roots and a safe, level entry area.
    # Distance to the OUTER boundary of the L, not to each source rectangle.
    # The shared z=-2 segment inside the stem is not an island edge: fading
    # both rectangles there carved a straight trench across otherwise smooth turf.
    if x<=-8.5:
        notch=math.hypot(x+8.5,z+2) if z<=-2 else -8.5-x
    else:
        notch=-2-z
    edge=min(x+18.5,18.5-x,z+12,12-z,notch)
    fade=max(0.,min(1.,edge/1.3))
    roots=min(1.,max(0.,(math.hypot(x+12,z+7)-2.5)/1.8))
    entry=min(1.,max(0.,(math.hypot(x+13,z-7)-2.5)/1.5))
    return max(0.,fade*roots*entry*(.20+.16*math.sin(x*.28+z*.17)+.10*math.cos(z*.55-x*.12)+.58*math.exp(-((x-7)**2/60+(z+7)**2/12))))

def build(Mesh,R):
    island=Mesh();terrain=[]
    def normal(x,z):
        n=np.array([height(x-.02,z)-height(x+.02,z),.04,height(x,z-.02)-height(x,z+.02)])
        return n/np.linalg.norm(n)
    for x0,x1,z0,z1 in RECTS:
        nx,nz=round((x1-x0)*2),round((z1-z0)*2)
        for ix in range(nx):
            for iz in range(nz):
                a=x0+ix*.5;b=a+.5;c=z0+iz*.5;d=c+.5
                p=[(a,height(a,c),c),(a,height(a,d),d),(b,height(b,d),d),(b,height(b,c),c)]
                ns=[normal(v[0],v[2]) for v in p]
                uv=[(x/8,z/8) for x,_,z in p]
                island.tri('grass',p[:3],uv=uv[:3],normals=ns[:3])
                island.tri('grass',[p[0],p[2],p[3]],uv=[uv[0],uv[2],uv[3]],normals=[ns[0],ns[2],ns[3]])
                # Collision follows the same continuous surface and winding as
                # the visible ground, without a wall on every metre-cell edge.
                for ids in ((0,1,2),(0,2,3)):
                    terrain.append([round(float(value),6) for i in ids for value in p[i]])
    outline=[(-18.5,-12),(18.5,-12),(18.5,-2),(-8.5,-2),(-8.5,12),(-18.5,12)]
    edge=[]
    for i,(x,z) in enumerate(outline):
        xx,zz=outline[(i+1)%6];n=math.ceil(math.hypot(xx-x,zz-z)/.75)
        for j in range(n):edge.append((x+(xx-x)*j/n,z+(zz-z)*j/n))
    rings=[]
    for j,(y,s) in enumerate([(0,1),(-.65,1),(-1.65,.98),(-3.5,.88),(-5.7,.66),(-8.1,.42),(-10.2,.20)]):
        ring=[]
        for i,(x,z) in enumerate(edge):
            shift=R.uniform(-.32,.32) if j>0 else 0
            xx=-8+(x+8)*s+shift;zz=-5+(z+5)*s+shift*.6
            xx=max(-18.5,min(18.5,xx));zz=max(-12,min(12,zz))
            ring.append((xx,y+(R.uniform(-.48,.48) if j>1 else 0),zz))
        rings.append(ring)
    for j in range(len(rings)-1):
        for i in range(len(edge)):
            k=(i+1)%len(edge);shade=R.uniform(.78,1.)
            material='soil' if j<2 else 'rock'
            island.quad(material,rings[j][i],rings[j][k],rings[j+1][k],rings[j+1][i],tint=(shade,shade,shade))
    for i in range(len(edge)):island.tri('rock',[(-8,-11.3,-5),rings[-1][i],rings[-1][(i+1)%len(edge)]],tint=(.78,.78,.78))
    # Real 3D curved blades, irregular clumps and open spaces. Ground texture
    # has no painted individual blades, avoiding a stretched carpet appearance.
    for _ in range(1100):
        x,z=R.uniform(-18.1,18.1),R.uniform(-11.6,11.6)
        if x>-8.9 and z>-2.4:continue
        if math.hypot(x+12,z+7)<1.55 or math.hypot(x+13,z-7)<.9:continue
        patch=.5+.5*math.sin(x*.65+math.sin(z*.8))
        if R.random()>patch*.65+.15:continue
        for blade in range(R.randint(5,9)):
            xx,zz=x+R.uniform(-.15,.15),z+R.uniform(-.15,.15);y=height(xx,zz)
            a=R.uniform(0,math.tau);w=R.uniform(.012,.025);h=R.uniform(.14,.42)
            across=np.array([math.cos(a)*w,0,math.sin(a)*w]);lean=np.array([math.cos(a+.6)*h*.28,0,math.sin(a+.6)*h*.28])
            base=np.array([xx,y+.008,zz]);mid=base+np.array([0,h*.40,0])+lean*.35;tip=base+np.array([0,h,0])+lean
            shade=R.choice([.275,.15,.40])
            # Match the meadow's cool tint in linear colour space.
            tint=tuple((1-shade+shade*channel)**(1/2.2) for channel in (.025,.045,.085))
            island.tri('blade',[base-across,base+across,mid+across*.22],uv=[(0,0),(1,0),(1,.4)],tint=tint)
            island.tri('blade',[base-across,mid+across*.22,mid-across*.22],uv=[(0,0),(1,.4),(0,.4)],tint=tint)
            island.tri('blade',[mid-across*.22,mid+across*.22,tip],uv=[(0,.4),(1,.4),(.5,1)],tint=tint)
    tree=Mesh()
    def tube(points,radii,sides=10):
        points=np.asarray(points);rings=[];normals=[]
        # Whole repeats close the seam; V follows actual curved length in m.
        # Texture scale no longer depends on the number of branch segments.
        turns=max(1,round(2*math.pi*max(radii)/1.1))
        distances=np.concatenate([[0],np.cumsum(np.linalg.norm(np.diff(points,axis=0),axis=1))])/1.1
        for i,p in enumerate(points):
            t=points[min(i+1,len(points)-1)]-points[max(i-1,0)];t/=np.linalg.norm(t)
            axis=np.cross(t,[0,0,1]);axis/=np.linalg.norm(axis);side=np.cross(t,axis);ring=[];ns=[]
            for k in range(sides):
                a=k*math.tau/sides;radial=axis*math.cos(a)+side*math.sin(a)
                furrow=1+.045*math.sin(a*7+i*.29)+.025*math.sin(a*11-i*.21)
                v=p+radial*radii[i]*furrow;v[1]=max(0.,v[1]);ring.append(v);ns.append(radial)
            rings.append(ring);normals.append(ns)
        for i in range(len(points)-1):
            for k in range(sides):
                kk=(k+1)%sides;v=[rings[i][k],rings[i][kk],rings[i+1][kk],rings[i+1][k]];n=[normals[i][k],normals[i][kk],normals[i+1][kk],normals[i+1][k]]
                uv=[(k/sides*turns,distances[i]),((k+1)/sides*turns,distances[i]),((k+1)/sides*turns,distances[i+1]),(k/sides*turns,distances[i+1])]
                tree.tri('bark',v[:3],uv=uv[:3],normals=n[:3]);tree.tri('bark',[v[0],v[2],v[3]],uv=[uv[0],uv[2],uv[3]],normals=[n[0],n[2],n[3]])
        for k in range(sides):tree.tri('bark',[points[-1],rings[-1][k],rings[-1][(k+1)%sides]])
    trunk=[(.20*math.sin(i*.55),i*.78,.18*math.sin(i*.38)) for i in range(17)]
    tube(trunk,[.90*(1-i/17)**.85+.035 for i in range(17)],24)
    tips=[]
    for i in range(TREE_MAIN_BRANCHES):
        a=i*2.39996+.2;base=4.2+i*.48;d=np.array([math.cos(a),.82,math.sin(a)]);d/=np.linalg.norm(d);start=np.array([0.,base,0.]);length=R.uniform(4.2,5.5)
        end=start+d*length
        end[0]*=TREE_CROWN_SPREAD;end[2]*=TREE_CROWN_SPREAD
        points=[start+(end-start)*t+np.array([0,t*t*.8,0]) for t in np.linspace(0,1,7)]
        tube(points,np.linspace(.34,.055,7),12)
        for j in range(TREE_SECONDARY_BRANCHES):
            b=a+(j-2)*.43;origin=np.asarray(points[3+j//2]);dd=np.array([math.cos(b)*.78,1.,math.sin(b)*.78]);dd/=np.linalg.norm(dd)
            extension=dd*R.uniform(2.3,3.5);extension[0]*=TREE_CROWN_SPREAD;extension[2]*=TREE_CROWN_SPREAD
            tip=origin+extension;tube([origin,(origin+tip)*.5,tip],[.105,.065,.014],8)
            tips.append(tip)
            tips.append((origin+tip)*.5)
            for k in range(TREE_TWIGS):
                angle=b+(k-1)*.6;leafTip=tip+np.array([math.cos(angle)*1.1*TREE_CROWN_SPREAD,.9+R.uniform(0,.6),math.sin(angle)*1.1*TREE_CROWN_SPREAD]);tube([tip,leafTip],[.025,.006],6);tips.append(leafTip)
    tips.extend([np.array([.3,15.8,0.]),np.array([-.3,16.4,.3])])
    for i in range(8):
        a=i*math.tau/8;length=R.uniform(1.4,2.1)
        tube([(0,.5,0),(math.cos(a)*length*.5,.15,math.sin(a)*length*.5),(math.cos(a)*length,.015,math.sin(a)*length)],[.22,.16,.012],10)
    # Small pointed, folded leaves, never closed spheres. Thousands of visible
    # gaps expose twigs and sky; the outline is asymmetric and finely broken up.
    for i in range(TREE_LEAVES):
        tip=tips[i%len(tips)];az=R.uniform(0,math.tau);cosine=R.uniform(-1,1);s=math.sqrt(1-cosine*cosine);r=R.random()**.4
        center=tip+np.array([math.cos(az)*s*1.15*TREE_CROWN_SPREAD,cosine*.95,math.sin(az)*s*1.15*TREE_CROWN_SPREAD])*r
        a=R.uniform(0,math.tau);tilt=R.uniform(-.6,.6)
        along=np.array([math.cos(a)*math.cos(tilt),math.sin(tilt),math.sin(a)*math.cos(tilt)])
        across=np.cross(along,[0,1,0]);across/=np.linalg.norm(across)
        length=R.uniform(.40,.64);width=length*R.uniform(.40,.56)
        normal=np.cross(across,along);normal/=np.linalg.norm(normal)
        v=[center-along*length*.55,center-across*width*.5-normal*.025,center+along*length*.55,center+across*width*.5-normal*.025]
        tint=R.choice([(.78,.86,.70),(.88,.95,.79),(.93,.98,.84),(.70,.79,.65)])
        for a,b,c in [(0,1,2),(2,3,0)]:tree.tri('leaves',[v[a],v[b],v[c]],uv=[(.5,0),(0,.5),(.5,1)],tint=tint)
    allY=[v[1] for group in tree.groups.values() for v in group];scale=19/max(allY)
    for group in tree.groups.values():
        for v in group:
            v[1]*=scale
            n=np.array([v[3],v[4]/scale,v[5]]);n/=np.linalg.norm(n);v[3:6]=n.tolist()
    return island,tree,terrain
