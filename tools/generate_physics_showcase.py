"""Build deterministic, non-uniform Voronoi prisms and ordinary mod resources.

No client graphics setting is used here. These prepared solid partitions are
validated again by the authoritative C++ damage model before they may detach.
"""
from pathlib import Path
import argparse
import json, math, random, struct, wave

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'mods/physics_exam'


def clip(poly, a, b, c):
    out = []
    for i, p in enumerate(poly):
        q = poly[(i+1) % len(poly)]
        dp, dq = a*p[0]+b*p[1]-c, a*q[0]+b*q[1]-c
        if dp <= 1e-9:
            out.append(p)
        if (dp < 0) != (dq < 0):
            t = dp/(dp-dq)
            out.append((p[0]+(q[0]-p[0])*t, p[1]+(q[1]-p[1])*t))
    return out


def area(poly):
    return sum(p[0]*poly[(i+1)%len(poly)][1]-p[1]*poly[(i+1)%len(poly)][0]
               for i,p in enumerate(poly))*.5


def centroid(poly):
    a = area(poly)
    return tuple(sum((p[k]+poly[(i+1)%len(poly)][k]) *
        (p[0]*poly[(i+1)%len(poly)][1]-poly[(i+1)%len(poly)][0]*p[1])
        for i,p in enumerate(poly))/(6*a) for k in range(2))


def glb(path, triangles, color=(1,1,1), metallic=0, roughness=.9, alpha=1):
    """Triangles contain (position, normal, color, UV); no external resources."""
    data = bytearray(); views=[]; access=[]
    def attr(values, n, kind, code=5126):
        while len(data)%4: data.append(0)
        start=len(data);fmt='f' if code==5126 else 'H'
        for v in values:
            for x in (v if isinstance(v,(tuple,list)) else [v]):
                data.extend(struct.pack('<'+fmt,x))
        views.append({'buffer':0,'byteOffset':start,'byteLength':len(data)-start})
        item={'bufferView':len(views)-1,'componentType':code,'count':len(values),'type':kind}
        if code==5126:
            item['min']=[min(v[i] for v in values) for i in range(n)]
            item['max']=[max(v[i] for v in values) for i in range(n)]
        access.append(item);return len(access)-1
    positions=[v[0] for v in triangles]
    attrs={'POSITION':attr(positions,3,'VEC3'),
           'NORMAL':attr([v[1] for v in triangles],3,'VEC3'),
           'COLOR_0':attr([v[2] for v in triangles],4,'VEC4'),
           'TEXCOORD_0':attr([v[3] for v in triangles],2,'VEC2')}
    indices=attr(list(range(len(positions))),1,'SCALAR',5123)
    material={'pbrMetallicRoughness':{'baseColorFactor':[*color,alpha],
             'metallicFactor':metallic,'roughnessFactor':roughness},'doubleSided':True}
    if alpha<1:material['alphaMode']='BLEND'
    doc={'asset':{'version':'2.0','generator':'NoContent prepared fracture v1'},
         'buffers':[{'byteLength':len(data)}],'bufferViews':views,'accessors':access,
         'materials':[material],'meshes':[{'primitives':[{'attributes':attrs,'indices':indices,'material':0}]}],
         'nodes':[{'mesh':0}],'scenes':[{'nodes':[0]}],'scene':0}
    encoded=json.dumps(doc,separators=(',',':')).encode()
    encoded+=b' '*((-len(encoded))%4);data+=b'\0'*((-len(data))%4)
    content=struct.pack('<II',len(encoded),0x4e4f534a)+encoded+struct.pack('<II',len(data),0x004e4942)+data
    path.write_bytes(struct.pack('<III',0x46546c67,2,len(content)+12)+content)


def prism_mesh(poly, thickness):
    out=[]
    def tri(points, normal, gray):
        for x,y,z in points:
            out.append(((x,y,z),normal,(gray,gray*.995,gray*.985,1),(x*.6+.5,y*.6+.5)))
    for sign in [-1,1]:
        z=sign*thickness*.5
        for i in range(1,len(poly)-1):
            ps=[poly[0],poly[i],poly[i+1]]
            if sign<0:ps.reverse()
            tri([(x,y,z) for x,y in ps],(0,0,sign),.88)
    for i,p in enumerate(poly):
        q=poly[(i+1)%len(poly)];dx,dy=q[0]-p[0],q[1]-p[1];length=math.hypot(dx,dy)
        normal=(dy/length,-dx/length,0);lo=-thickness*.5;hi=-lo
        tri([(p[0],p[1],lo),(q[0],q[1],lo),(q[0],q[1],hi)],normal,.66)
        tri([(p[0],p[1],lo),(q[0],q[1],hi),(p[0],p[1],hi)],normal,.66)
    return out


def chipped_prism_mesh(poly, thickness, seed):
    """Render mesh for a detached concrete piece, inside its original convex prism."""
    rng = random.Random(seed)
    boundary = []
    for index, (ax, ay) in enumerate(poly):
        bx, by = poly[(index + 1) % len(poly)]
        length = math.hypot(bx - ax, by - ay)
        steps = max(1, math.ceil(length / .10))
        for step in range(steps):
            t = (step + rng.uniform(-.23, .23)) / steps if step else 0
            boundary.append((ax + (bx - ax) * t, ay + (by - ay) * t))

    depth = min(.032, thickness * .13)
    # The contact hull is the original prism. Vary the visual cuts inward, with
    # a chipped band at the rim and flatter exposed concrete in the middle.
    def inset(x, y, amount):
        radius = math.hypot(x, y)
        scale = 1 - min(.22, amount / radius)
        return x * scale, y * scale

    edge_grain = [rng.random() for _ in boundary]
    levels = [-.5, -.31, -.10, .13, .33, .5] if thickness > .2 else [-.5, -.19, .17, .5]
    rings = []
    for level in levels:
        rim = abs(level) == .5
        ring = []
        for (x, y), grain in zip(boundary, edge_grain):
            chip = depth * (.20 + grain * .65 + rng.random() * .15)
            z = level * thickness
            if rim:
                z -= math.copysign(chip * rng.uniform(.34, .88), z)
            else:
                chip *= rng.uniform(.04, .80)
                z += rng.uniform(-.19, .19) * depth
            shade = .59 + .11 * grain + .10 * rng.random()
            ring.append(((*inset(x, y, chip), z), shade))
        rings.append(ring)

    triangles = []

    def triangle(a, b, c):
        u = [b[0][k] - a[0][k] for k in range(3)]
        v = [c[0][k] - a[0][k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        magnitude = math.sqrt(sum(k * k for k in n))
        normal = tuple(value / magnitude for value in n)
        for (x, y, z), gray in (a, b, c):
            triangles.append(((x, y, z), normal, (gray, gray * .985, gray * .96, 1), (x * .6 + .5, y * .6 + .5)))

    count = len(boundary)
    for layer, (lower, upper) in enumerate(zip(rings, rings[1:])):
        for i in range(count):
            j = (i + 1) % count
            if (i + layer) % 2:
                triangle(lower[i], lower[j], upper[i])
                triangle(lower[j], upper[j], upper[i])
            else:
                triangle(lower[i], lower[j], upper[j])
                triangle(lower[i], upper[j], upper[i])

    for sign, outer in ((-1, rings[0]), (1, rings[-1])):
        face_z = sign * thickness * .5
        center = ((0, 0, face_z), .89)
        # Keep most of the original cast surface flat while the rim breaks away.
        inner = [((*inset(x, y, depth * (1 + .8 * grain)), face_z), .86 + .06 * grain)
                 for (x, y), grain in zip(boundary, edge_grain)]
        for i in range(count):
            j = (i + 1) % count
            for a, b, c in ((center, inner[i], inner[j]), (inner[i], outer[i], outer[j]),
                            (inner[i], outer[j], inner[j])):
                triangle(a, c, b) if sign < 0 else triangle(a, b, c)
    return triangles


def detached_meshes_only():
    prefabs = json.loads((MOD / 'server/prefabs.json').read_text(encoding='utf-8'))
    count = 0
    for wall_index, suffix in enumerate(('thin', 'thick')):
        wall = prefabs[f'physics_exam.wall_{suffix}']
        for index, fragment in enumerate(wall['fracture']):
            for surface, slot in enumerate(('detached', 'surface')):
                prefab = prefabs[fragment[slot]]
                prism, = prefab['physics']['colliders']
                assert prism['shape'] == 'convex_prism' and prefab['physics']['type'] == 'dynamic'
                poly = [(x, y) for x, y, _ in prism['polygon']]
                seed = 1837 + 1000 * wall_index + 2 * index + surface
                glb(MOD / prefab['world_model'], chipped_prism_mesh(poly, prism['size'][2], seed))
                count += 1
    print(f'Updated {count} detached visual meshes from existing collision shapes.')


def neighbors(a,b):
    shared=0
    for p in a:
        if any(math.hypot(p[0]-q[0],p[1]-q[1])<1e-6 for q in b):shared+=1
    return shared>=2


def sound(path, kind):
    rng=random.Random(1519);rate=22050;n=int(rate*.42);values=[];last=0
    for i in range(n):
        t=i/rate;noise=rng.uniform(-1,1);last=last*.65+noise*.35
        if kind=='metal':v=sum(math.sin(2*math.pi*f*t)*math.exp(-t*d) for f,d in [(380,11),(927,14),(1723,22)])*.18+noise*math.exp(-t*48)*.16
        elif kind=='water':v=last*.8*math.exp(-t*9)+math.sin(2*math.pi*(150+900*t)*t)*math.exp(-t*24)*.1
        else:v=last*.9*math.exp(-t*17)+math.sin(2*math.pi*93*t)*math.exp(-t*25)*.14
        values.append(int(max(-1,min(1,v)) * 26000))
    with wave.open(str(path),'wb') as f:
        f.setnchannels(1);f.setsampwidth(2);f.setframerate(rate);f.writeframes(struct.pack('<'+'h'*n,*values))


def add_compound_fracture_groups(definitions):
    # Authored sets of adjacent cells around the common impact zone.
    memberships = [(13, 14, 21), (9, 10, 11), (12, 15), (17, 18)]
    group_ids = []
    for suffix in ("thin", "thick"):
        wall = definitions["physics_exam.wall_" + suffix]
        cells = wall["fracture"]
        groups = []
        for index, members in enumerate(memberships):
            cell_shapes = [definitions[cells[i]["detached"]]["physics"]["colliders"][0] for i in members]
            areas = [area([tuple(p[:2]) for p in shape["polygon"]]) for shape in cell_shapes]
            origin = [sum(cells[i]["position"][axis] * a for i, a in zip(members, areas)) / sum(areas)
                      for axis in range(3)]
            colliders, triangles = [], []
            for i, shape in zip(members, cell_shapes):
                offset = [p - q for p, q in zip(cells[i]["position"], origin)]
                colliders.append(dict(shape, offset=offset))
                outline = [(p[0] + offset[0], p[1] + offset[1]) for p in shape["polygon"]]
                triangles.extend(prism_mesh(outline, shape["size"][2]))
            name = f"fr_{suffix}_group_{index:02d}"
            qualified = "physics_exam." + name
            resource = f"models/{name}.glb"
            glb(MOD / resource, triangles)
            definitions[qualified] = {
                "label": name, "parts": [{"shape": "box", "size": [1, 1, cell_shapes[0]["size"][2]]}],
                "world_model": resource, "physics": {"type": "dynamic", "density": 2400,
                    "friction": .65, "restitution": .05, "colliders": colliders},
            }
            groups.append({"detached": qualified, "position": origin, "members": list(members)})
            group_ids.append(qualified)
        wall["fracture_groups"] = groups
    return group_ids


def refresh_fracture_groups():
    path = MOD / "server/prefabs.json"
    definitions = json.loads(path.read_text(encoding="utf-8"))
    group_ids = add_compound_fracture_groups(definitions)
    path.write_text(json.dumps(definitions, indent=2) + "\n", encoding="utf-8")
    path = MOD / "manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    manifest["version"] = "0.8.0"
    manifest["content"].extend(group for group in group_ids if group not in manifest["content"])
    next(entry for entry in manifest["settings"] if entry["id"] == "server_debris_budget")["min"] = 4
    path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main():
    (MOD/'models').mkdir(exist_ok=True);(MOD/'sounds').mkdir(exist_ok=True)
    path=MOD/'server/prefabs.json';defs=json.loads(path.read_text(encoding='utf-8'))
    # Large perimeter cells and a dense, offset impact region. This is a 2D
    # Voronoi cross-section extruded into 3D solids, not volumetric 3D Voronoi.
    seeds=[(-1.8,-1.25),(0,-1.25),(1.8,-1.25),(-1.85,0),(1.8,0),(-1.8,1.25),(0,1.25),(1.8,1.25),
           (-.6,-.7),(0,-.7),(.5,-.75),(1,-.6),(1.2,-.1),(.5,-.2),(.15,.1),(.8,.25),
           (1.15,.7),(.5,.7),(-.15,.65),(-.7,.45),(-.9,-.1),(.45,.1),(1.4,.35),(-1.1,1.0)]
    polygons=[]
    for sx,sy in seeds:
        poly=[(-2,-1.5),(2,-1.5),(2,1.5),(-2,1.5)]
        for tx,ty in seeds:
            if (sx,sy)==(tx,ty):continue
            poly=clip(poly,2*(tx-sx),2*(ty-sy),tx*tx+ty*ty-sx*sx-sy*sy)
        assert len(poly)>=3 and area(poly)>.008
        polygons.append(poly)
    assert abs(sum(map(area,polygons))-12)<1e-7
    graph=[[j for j,other in enumerate(polygons) if j!=i and neighbors(poly,other)] for i,poly in enumerate(polygons)]
    for suffix,t in [('thin',.3),('thick',.6)]:
        recipes=[]
        for i,poly in enumerate(polygons):
            cx,cy=centroid(poly);local=[(x-cx,y-cy) for x,y in poly]
            sx=max(abs(p[0]) for p in local)*2;sy=max(abs(p[1]) for p in local)*2
            names={}
            for kind,depth,motion in [('s',t,'static'),('d',t,'dynamic'),('b',t*.6,'static'),('f',t*.4,'dynamic')]:
                name=f'fr_{suffix}_{i:02d}_{kind}';qualified='physics_exam.'+name;names[kind]=qualified
                model=f'models/{name}.glb'
                if motion=='static':glb(MOD/model,prism_mesh(local,depth))
                defs[qualified]={'label':name,'parts':[{'shape':'box','size':[sx,sy,depth]}],
                    'world_model':model,'physics':{'type':motion,'density':2400,'friction':.65,'restitution':.05,
                    'colliders':[{'shape':'convex_prism','size':[sx,sy,depth],'polygon':[[x,y,0] for x,y in local]}]}}
            recipes.append({'fixed':names['s'],'detached':names['d'],'backing':names['b'],'surface':names['f'],
                'position':[cx,cy,0],'zone':(1 if cx>=0 else 0)+(2 if cy>=0 else 0),
                'anchored':any(abs(x)>1.99999 or abs(y)>1.49999 for x,y in poly),'neighbors':graph[i]})
        defs['physics_exam.wall_'+suffix]['fracture']=recipes
    def box(name,size,motion='static',color=(.5,.53,.55),parts=None):
        defs['physics_exam.'+name]={'label':name,'parts':parts or [{'shape':'box','size':size,'color':color}],
            'physics':{'type':motion,'density':7800 if motion=='dynamic' else 500,'friction':.65,'restitution':.04}}
    box('show_cube',[.9,.9,.9],'dynamic')
    box('show_plank',[1.8,.32,.65],'dynamic')
    defs['physics_exam.show_ball']={'label':'solid rubber','parts':[{'shape':'sphere','radius':.55}],
                                  'physics':{'type':'dynamic','density':1100,'friction':.95,'restitution':.85}}
    box('show_deck',[1.4,.15,1.0],'dynamic',parts=[
        {'shape':'box','size':[1.4,.02,1.0],'offset':[0,.065,0],'color':[.55,.59,.64]},
        {'shape':'box','size':[1.4,.08,.025],'offset':[0,0,-.45],'color':[.28,.32,.36]},
        {'shape':'box','size':[1.4,.08,.025],'offset':[0,0,.45],'color':[.28,.32,.36]}])
    box('show_bolt',[.25,.25,.25],'dynamic',(.75,.44,.16))
    box('show_anchor',[.5,.4,.5])
    box('show_unit',[1,1,1],color=(.65,.67,.68))
    box('show_dark',[1,1,1],color=(.12,.15,.18))
    box('show_accent',[1,1,1],color=(.2,.52,.59))
    glb(MOD/'models/show_water.glb',[
        (p,(0,1,0),(.6,.85,.94,1),uv) for p,uv in [
        ((-5,0,-3),(0,0)),((-5,0,3),(0,1)),((5,0,3),(1,1)),
        ((-5,0,-3),(0,0)),((5,0,3),(1,1)),((5,0,-3),(1,0))]],
        color=(.26,.55,.65),roughness=.2,alpha=.55)
    defs['physics_exam.show_water']={'label':'showcase water','parts':[{'shape':'box','size':[10,.02,6]}],
        'world_model':'models/show_water.glb','surface_effect':'water','cast_shadows':False,'receive_shadows':False,
        'physics':{'type':'static','colliders':[{'shape':'box','size':[.25,.25,.25],'offset':[0,-30,0]}]}}
    path.write_text(json.dumps(defs,indent=2)+'\n',encoding='utf-8')
    manifest=json.loads((MOD/'manifest.json').read_text(encoding='utf-8'))
    manifest.update(version='0.5.0',content=list(defs),name='Physics Lib — Cinematic Showcase',description='Три опыта в реальном времени: неравномерное разрушение бетона, материалы в воде и мост с разрушаемыми подвесами.')
    for capability in ['world_lighting','input_capture','world_query']:
        if capability not in manifest['capabilities']:manifest['capabilities'].append(capability)
    manifest['settings']=[
        {'id':'effects_quality','label':'Качество эффектов (не меняет физику)','type':'choice','choices':['Low','Medium','High','Ultra'],'default':'Medium'},
        {'id':'server_debris_budget','label':'Бюджет физических обломков сервера','type':'number','min':16,'max':48,'default':40},
        {'id':'load_step','label':'Прибавка нагрузки B (Н)','type':'number','min':1000,'max':20000,'default':4000}]
    manifest['controls']='1/2/3: experiment | N: start/next | B: increase load | R: realtime tour | C: free camera | H: metrics'
    (MOD/'manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    worlds=json.loads((MOD/'server/worlds.json').read_text(encoding='utf-8'));worlds[0]['name']='Physics Lib — испытательный полигон'
    (MOD/'server/worlds.json').write_text(json.dumps(worlds,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    for kind in ['metal','water','concrete']:sound(MOD/f'sounds/{kind}.wav',kind)
    report={'seed_layout':seeds,'count':len(polygons),'area':sum(map(area,polygons)),
            'min_area':min(map(area,polygons)),'max_area':max(map(area,polygons)),
            'neighbors':graph,'prefabs':len(defs),'method':'nonuniform 2D Voronoi extruded into 3D convex prisms'}
    out=ROOT/'docs/evidence/physics-showcase';out.mkdir(parents=True,exist_ok=True)
    (out/'geometry.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    detached_meshes_only()
    refresh_fracture_groups()
    print(json.dumps({k:report[k] for k in ['count','area','min_area','max_area','prefabs']}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--detached-visuals', action='store_true', help='Update only the detached concrete GLB meshes')
    parser.add_argument('--fracture-groups', action='store_true', help='Update only compound fracture assets and recipes')
    args = parser.parse_args()
    if args.fracture_groups:
        refresh_fracture_groups()
    elif args.detached_visuals:
        detached_meshes_only()
    else:
        main()
