"""Build deterministic dense furniture pairs; no packing search runs in-game."""
from pathlib import Path
import json, math, random
root = Path(__file__).resolve().parents[1] / 'mods' / 'stoolchair'
recipes = json.loads((root/'server/prefabs.json').read_text(encoding='utf-8'))
def dot(a,b): return sum(x*y for x,y in zip(a,b))
def cross(a,b): return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def orientation(rng):
    u,v,t=rng.random(),rng.random(),rng.random()
    return [float(f'{v:.7g}') for v in (math.sqrt(u)*math.cos(math.tau*t),math.sqrt(1-u)*math.sin(math.tau*v),math.sqrt(1-u)*math.cos(math.tau*v),math.sqrt(u)*math.sin(math.tau*t))]
def matrix(q):
    w,x,y,z=q
    return ((1-2*(y*y+z*z),2*(x*y-w*z),2*(x*z+w*y)),(2*(x*y+w*z),1-2*(x*x+z*z),2*(y*z-w*x)),(2*(x*z-w*y),2*(y*z+w*x),1-2*(x*x+y*y)))
def bounds(parts,m):
    lo,hi=[math.inf]*3,[-math.inf]*3
    for p in parts:
        for j,row in enumerate(m):
            c=dot(row,p['offset']); h=sum(abs(row[k])*p['size'][k]/2 for k in range(3))
            lo[j]=min(lo[j],c-h); hi[j]=max(hi[j],c+h)
    return lo,hi

def boxes(parts,row):
    m=matrix(row[:4]);s=row[4];offset=row[5:8];axes=tuple(zip(*m));result=[]
    for p in parts:
        c=tuple(dot(r,p['offset'])*s+offset[j] for j,r in enumerate(m));half=tuple(v*s/2 for v in p['size'])
        radius=tuple(sum(abs(axes[k][j])*half[k] for k in range(3)) for j in range(3))
        result.append((c,axes,half,tuple(c[j]-radius[j] for j in range(3)),tuple(c[j]+radius[j] for j in range(3))))
    return result

def overlap(a,b):
    if any(a[4][i]+.002<=b[3][i] or b[4][i]+.002<=a[3][i] for i in range(3)):return False
    d=tuple(b[0][i]-a[0][i] for i in range(3))
    for axis in (*a[1],*b[1],*(cross(x,y) for x in a[1] for y in b[1])):
        n=dot(axis,axis)
        if n<1e-12: continue
        ra=sum(a[2][j]*abs(dot(axis,a[1][j])) for j in range(3));rb=sum(b[2][j]*abs(dot(axis,b[1][j])) for j in range(3))
        if abs(dot(d,axis))>=ra+rb+.001*math.sqrt(n):return False
    return True

packing=['local furniturePacking={']; gains=[]
for index,name in enumerate(('wall_chair','wall_stool','floor_stool')):
    parts=recipes['stoolchair.'+name]['parts'];rng=random.Random(0x53434842+index);packing.append(name+'={')
    for _ in range(32):
        candidates=[]
        for _ in range(8):
            q=orientation(rng);lo,hi=bounds(parts,matrix(q));s=.994/max(hi[j]-lo[j] for j in range(3))
            candidates.append(q+[s]+[-(lo[j]+hi[j])*s/2 for j in range(3)])
        primary=max(candidates,key=lambda a:a[4]);primary_boxes=boxes(parts,primary);best=None
        for attempt in range(384):
            q=orientation(rng);lo,hi=bounds(parts,matrix(q));s=.994/max(hi[j]-lo[j] for j in range(3))*rng.uniform(.22,.82)
            if best and s<=best[4]:continue
            center=[rng.uniform(-.497+(hi[j]-lo[j])*s/2,.497-(hi[j]-lo[j])*s/2) for j in range(3)]
            row=q+[s]+[center[j]-(lo[j]+hi[j])*s/2 for j in range(3)]
            other=boxes(parts,row)
            if not any(overlap(a,b) for a in primary_boxes for b in other):best=row
        if best is None: raise RuntimeError('Could not fit a second furniture object')
        pair=[[float(f'{v:.7g}') for v in row] for row in (primary,best)]
        pair_boxes=[box for row in pair for box in boxes(parts,row)]
        low=min(b[3][1] for b in pair_boxes);high=max(b[4][1] for b in pair_boxes)
        packing.append('{'+','.join('{'+','.join(f'{v:.7g}' for v in row)+'}' for row in pair)+f',{low:.7g},{high:.7g}'+'},')
        gains.append(1+(best[4]/primary[4])**3)
    packing.append('},')
packing.append('}\n')
script='-- Generated: dense furniture pairs + source/*.lua\n'+'\n'.join(packing)+'\n'.join(p.read_text(encoding='utf-8') for p in sorted((root/'source').glob('*.lua')))
if len(script.encode('utf-8'))>65536:raise ValueError('Lua entry exceeds 64 KiB')
(root/'client/main.lua').write_bytes(script.encode('utf-8'))
print(f'StoolChair: 96 packed pairs, mean wood volume x{sum(gains)/len(gains):.3f}, {len(script.encode("utf-8"))} bytes')
