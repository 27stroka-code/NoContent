"""Compile a Blender map or model into an ordinary NoContent mod directory."""
import argparse
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile
import time
from uuid import uuid4

from gltf import (Gltf, ImportErrorDetail, LegacyMesh, cross, dot, local_resource,
                  read_bounded, require, unit)
from measure import peak_mib


TOOL = Path(__file__).resolve().parent
SUPPORTED = {'.blend','.glb','.gltf','.obj'}
MARKER = 'import-report.json'
MAX_SCRIPT = 64 * 1024


def digest(path):
    with Path(path).open('rb') as stream:
        from hashlib import file_digest
        return file_digest(stream, 'sha256').hexdigest()


def json_file(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False)+'\n', encoding='utf-8')


def identifier(name):
    name = re.sub(r'[^a-z0-9]+','_',name.lower()).strip('_')
    return (name if name and name[0].isalpha() else 'obj_'+name)[:42]


def title(name, limit=80):
    return name.encode('utf-8')[:limit].decode('utf-8','ignore') or 'Imported object'


def number(value, low, high, label):
    require(type(value) in (int,float) and math.isfinite(value) and low <= value <= high,
            f'{label} must be between {low} and {high}')
    return value


def lua_string(value):
    # Lua decimal escapes are exactly three digits and cannot consume adjacent digits.
    return '"' + ''.join(('\\'+c) if c in '"\\' else (f'\\{ord(c):03}' if ord(c)<32 or ord(c)==127 else c)
                         for c in value) + '"'


def lua(value):
    if isinstance(value, str):
        return lua_string(value)
    if isinstance(value, bool):
        return 'true' if value else 'false'
    if isinstance(value, list) or isinstance(value, tuple):
        return '{'+','.join(lua(x) for x in value)+'}'
    if isinstance(value, dict):
        return '{'+','.join('['+lua(k)+']='+lua(v) for k,v in value.items())+'}'
    if value is None:
        return 'nil'
    if isinstance(value, (float,int)):
        return format(value,'.9g')
    raise TypeError(type(value))


def obj_dependencies(path):
    deps = set()
    root = path.parent
    for line in read_bounded(path).decode('utf-8-sig').splitlines():
        if line.lstrip().startswith('mtllib '):
            for item in shlex.split(line.strip()[7:], comments=True, posix=True):
                deps.add(local_resource(root,item))
    for mtl in tuple(deps):
        for line in read_bounded(mtl, 2*1024*1024).decode('utf-8-sig').splitlines():
            parts = shlex.split(line, comments=True, posix=True)
            if parts and (parts[0].lower().startswith('map_') or parts[0].lower() in {'bump','norm','disp','decal','refl'}):
                require(len(parts)>=2, f'{mtl.name}: missing texture path')
                resource = local_resource(mtl.parent, parts[-1])
                require(resource.is_relative_to(root), f'{resource.name}: texture escaped OBJ project')
                deps.add(resource)
    return deps


def blender_path(setting):
    explicit = setting or os.environ.get('NOCONTENT_BLENDER')
    if explicit:
        path = Path(explicit).resolve()
        require(path.is_file(), f'Blender executable not found: {path}')
        return path
    candidates = [shutil.which('blender')]
    candidates.extend(Path(os.environ.get('ProgramFiles', 'C:/Program Files')).glob('Blender Foundation/*/blender.exe'))
    candidates.extend(Path('C:/NoContent-deps/blender-import').glob('*/blender.exe'))
    for item in reversed(candidates):
        if item and Path(item).is_file():
            return Path(item).resolve()
    raise ImportErrorDetail('Blender was not found. Use --blender or pass a GLB/glTF. Prepared mods load without Blender.')


def canonical_source(path, work, executable):
    suffix = path.suffix.lower()
    if suffix in ('.glb','.gltf'):
        return path, set(), [], 1., None
    dependencies = obj_dependencies(path) if suffix == '.obj' else set()
    converted, diagnostics = work/'source.glb', work/'blender-report.json'
    cmd = [str(executable),'--background','--factory-startup','--disable-autoexec','--offline-mode']
    if suffix=='.blend':
        cmd.append(str(path))
    cmd.extend(('--python-exit-code','19','--python',str(TOOL/'blender_export.py'),'--',
                str(path),str(converted),str(diagnostics)))
    result = subprocess.run(cmd, encoding='utf-8', errors='replace', capture_output=True, timeout=240)
    require(result.returncode==0 and converted.is_file() and diagnostics.is_file(),
            f'{path.name}: Blender conversion failed ({result.returncode})\n{result.stdout[-3000:]}\n{result.stderr[-3000:]}')
    info = json.loads(diagnostics.read_text(encoding='utf-8'))
    return (converted, dependencies | {Path(x) for x in info['dependencies']}, info['warnings'],
            info['metres_per_unit'],info['blender_peak_mib'])


def collision_kind(node, default):
    custom = node.get('extras', {})
    name = node.get('name','')
    if 'nc_collision' in custom:
        return str(custom['nc_collision']).lower()
    kind = re.match(r'^COL_(Box|Sphere|Cylinder|Mesh|Convex|Capsule)_',name,re.IGNORECASE)
    return kind[1].lower() if kind else default


def bounds_collider(mesh, kind):
    size = [max(.02, b-a) for a,b in zip(mesh.min,mesh.max)]
    center = [(a+b)*.5 for a,b in zip(mesh.min,mesh.max)]
    if kind == 'sphere':
        size = [max(size)]*3
    elif kind == 'cylinder':
        size[0] = size[2] = max(size[0],size[2])
    elif kind == 'capsule':
        size[0] = size[2] = max(size[0],size[2])
        size[1] = max(size[1],size[0])
    require(max(size) <= 20, 'primitive collider extends beyond 20 m. Use mesh on static objects, or split terrain.')
    collider = {'shape':kind,'size':size,'offset':center}
    if kind == 'convex':
        try:
            from scipy.spatial import ConvexHull, QhullError
        except ImportError as error:
            raise ImportErrorDetail('convex export requires scipy in the author Python environment') from error
        points = sorted(mesh.hull_points)
        require(len(points)>=4,'convex collider requires at least four noncoplanar points')
        try:
            hull = ConvexHull(points)
        except QhullError as error:
            raise ImportErrorDetail('convex collider is degenerate or coplanar') from error
        require(len(hull.vertices)<=256,'convex hull exceeds 256 vertices; simplify the collider helper')
        collider.update(shape='convex_hull',volume=float(hull.volume),
                        vertices=[[points[i][axis]-center[axis] for axis in range(3)] for i in hull.vertices])
    return collider


def colliders(node, mesh, helpers):
    props = node.get('extras', {})
    kind = collision_kind(node,'box')
    motion = props.get('nc_body_type','static')
    require(motion in ('static','dynamic','kinematic'), f'invalid nc_body_type {motion!r}')
    if kind in ('none','mesh') and not helpers:
        require(motion=='static', f'{kind} collision is available for static geometry')
        return {'type':'static','enabled':False}
    children = helpers or [(kind,mesh,(0.,0.,0.))]
    require(len(children) <= 10, 'compound collider limit is 10')
    geometry = []
    for shape, data, relative in children:
        require(shape in ('box','sphere','cylinder','capsule','convex'),
                f'unsupported collider {shape!r}')
        collider = bounds_collider(data,shape)
        collider['offset'] = [a+b for a,b in zip(collider['offset'],relative)]
        geometry.append(collider)
    config = {'type':motion,'colliders':geometry, 'friction':.5, 'restitution':.1}
    for field,low,high in [('mass',.001,10000),('density',.001,100000),('friction',0,1),('restitution',0,1)]:
        if 'nc_'+field in props:
            config[field] = number(props['nc_'+field],low,high,'nc_'+field)
    if 'mass' in config:
        config.pop('density',None)
    return config


def light_data(doc, node, transform, key, scale, warn):
    link = node.get('extensions',{}).get('KHR_lights_punctual')
    if not link:
        return None
    from gltf import index
    light = index(doc.data.get('extensions',{}).get('KHR_lights_punctual',{}).get('lights',[]), link['light'], 'light')
    kind = light['type']
    require(kind in ('point','spot','directional'), f'{key}: unsupported light type {kind}')
    color = [number(x,0,10000,'light channel') for x in light.get('color',(1,1,1))]
    peak = max(1, *color)
    color = [x/peak for x in color]
    power = number(light.get('intensity',1),0,1e8,'light intensity')*scale*peak
    if power > 20000:
        warn(f'{key}: legacy light intensity clamped to 20000')
    distance = light.get('range',min(128,max(5,math.sqrt(power)*1.7)))
    properties = {'experimental_version':0,'units':'legacy','kind':kind,'color_space':'linear',
            **dict(zip(('x','y','z'),transform[12:15])),**dict(zip(('r','g','b'),color)),
            'intensity':min(power,20000),'range':max(.25,min(128,distance)),
            'shadows':node.get('extras',{}).get('nc_light_shadows',True) is not False,'gi':True}
    if kind!='point':
        properties.update(dict(zip(('direction_x','direction_y','direction_z'),unit(tuple(-x for x in transform[8:11])))))
        if kind=='spot':
            spot = light.get('spot',{})
            properties['outer_cone'] = number(spot.get('outerConeAngle',math.pi/4),.001,math.pi/2,'outer cone')
            properties['inner_cone'] = number(spot.get('innerConeAngle',0),0,properties['outer_cone']-.0001,'inner cone')
    return {'key':key,'properties':properties}


def compile_mod(path, out, args, notes, scale):
    doc = Gltf(path)
    nodes = list(doc.walk(scale))
    if doc.data.get('animations'):
        notes.append('Animation clips are outside this static import profile. Export the intended frame.')
    objects, lights, prefab_ids, recipes, regions = [], [], [], {}, []
    next_id = 0
    spawn = None
    world_light = None
    mesh_cache = {}
    overrides = {}
    visible_names = {node.get('name',trail[-1]) for _,node,_,trail in nodes
                     if 'mesh' in node and not trail[-1].lower().startswith('col_')}
    for item, node, transform, trail in nodes:
        label = trail[-1]
        if not label.lower().startswith('col_'):
            continue
        require('mesh' in node, f'{label}: collider helper must contain geometry')
        target = node.get('extras',{}).get('nc_target',label.split('_',2)[-1])
        require(target in visible_names, f'{label}: no visual object {target!r}, specify nc_target')
        helper = LegacyMesh(doc, notes.append)
        helper_mode = collision_kind(node,'box')
        helper.build(node,transform,label,helper_mode=='mesh',helper_mode=='convex')
        overrides.setdefault(target,[]).append((collision_kind(node,'box'),helper,transform[12:15]))

    for item,node,transform,trail in nodes:
        name = trail[-1]
        if name.lower().startswith('col_'):
            continue
        key = f'{identifier(name)}_{item}'
        location = transform[12:15]
        extras = node.get('extras',{})
        if 'nc_world_light_rgb' in extras:
            rgb = extras['nc_world_light_rgb']
            require(isinstance(rgb,list) and len(rgb)==3, 'invalid Blender World RGB')
            world_light = [number(channel,0,10000,'Blender World RGB') for channel in rgb]
        if extras.get('nc_spawn') or name.casefold() in ('spawn','player_spawn','nc_spawn'):
            require(spawn is None, 'more than one player spawn marker')
            spawn = list(location)
        light = light_data(doc,node,transform,f'light_{item}',args.light_scale,notes.append)
        if light:
            lights.append(light)
        if 'mesh' not in node:
            continue
        require(all(abs(x)<=1000 for x in location), f'{name}: object is outside ±1000 metres')
        kind = collision_kind(node,'box')
        helpers = overrides.get(name,[])
        triangle_sources = []
        if any(s[0]=='mesh' for s in helpers):
            require(len(helpers)==1 and extras.get('nc_body_type','static')=='static',
                    f'{name}: a mesh collider must be the only collider on a static object')
            _, helper, offset = helpers[0]
            triangle_sources.append((helper,offset))
            helpers = []
            kind = 'mesh'

        try:
            cache_key = (node['mesh'], tuple(transform[i] for i in (0,1,2,4,5,6,8,9,10)),
                         kind=='mesh' and not triangle_sources, kind=='convex' and not helpers)
            require('skin' not in node, 'skin requires a separate animation workflow')
            if cache_key in mesh_cache:
                asset, mesh = mesh_cache[cache_key]
            else:
                mesh = LegacyMesh(doc, notes.append)
                binary = mesh.build(node,transform,doc.data['meshes'][node['mesh']].get('name',name),
                                    kind=='mesh' and not triangle_sources, kind=='convex' and not helpers)
                asset = 'models/'+sha256(binary).hexdigest()[:24]+'.glb'
                (out/asset).write_bytes(binary)
                mesh_cache[cache_key] = asset,mesh
            if kind=='mesh' and not triangle_sources:
                triangle_sources.append((mesh,location))
            if triangle_sources:
                require(extras.get('nc_body_type','static')=='static', 'triangles cannot be dynamic')
                for source, origin in triangle_sources:
                    triangles = []
                    for face in source.triangles:
                        tri = [face[i]+origin[i%3] for i in range(9)]
                        a = [tri[3+i]-tri[i] for i in range(3)]
                        b = [tri[6+i]-tri[i] for i in range(3)]
                        area = cross(a,b)
                        if dot(area,area)>1e-14:
                            require(all(abs(x)<=1000 for x in tri) and
                                    all(max(tri[i::3])-min(tri[i::3])<=64 for i in range(3)), 'static triangle outside map budget')
                            triangles.append(tri)
                    require(triangles, 'static collider contains no nondegenerate triangles')
                    batch_size = 128 if args.scene else 512
                    for start in range(0,len(triangles),batch_size):
                        regions.append({'id':f'surface_{len(regions)}','triangles':triangles[start:start+batch_size]})
                physics = {'enabled':False,'type':'static'}
            else:
                relative = [(shape, helper, tuple(offset[i]-location[i] for i in range(3)))
                            for shape,helper,offset in helpers]
                physics = colliders(node,mesh,relative)
        except (ImportErrorDetail, KeyError, IndexError, ValueError) as error:
            raise ImportErrorDetail(f'{path.name} / {name}: {error}') from error
        prefab = f'{args.id}.{key}'
        next_id += 1
        require(len(prefab)<=64 and next_id<=256,'prefab budget is 256, with a 64-character qualified ID')
        prefab_ids.append(prefab)
        recipes[prefab] = {'label':title(name), 'world_model':asset, 'physics':physics,
                           'parts':[{'shape':'box','size':[.02,.02,.02],'color':[1,1,1]}]}
        metadata = {k:v for k,v in extras.items() if isinstance(k,str) and len(k)<=80 and
                    (isinstance(v,(bool,int,float)) or isinstance(v,str) and len(v.encode('utf-8'))<=512)}
        objects.append({'key':key,'name':name,'trail':'/'.join(trail), 'metadata':metadata,
                        'prefab':prefab,'position':list(location),'surface':bool(triangle_sources)})
    require(objects,'the active scene contains no visible mesh to import')
    require(len(regions)<=128 and len(lights)<=256,'legacy region or light budget exceeded')
    capabilities = ['world_geometry','world_lighting','player_movement','session_files'] if args.map else []
    if args.scene:
        capabilities = ['world_geometry','world_lighting','session_files','ui_overlay']
        if not args.global_lighting and any(light['properties']['kind']=='directional' for light in lights):
            notes.append('Directional lights affect the whole map. Use --global-lighting to include them in a scene insert.')
            lights = [light for light in lights if light['properties']['kind']!='directional']
    capabilities = list(dict.fromkeys([*capabilities,*args.capability]))
    if any(not recipe['physics'].get('enabled',True) for recipe in recipes.values()):
        capabilities.append('visual_only_prefabs')
    if any(c['shape'] in ('capsule','convex_hull')
           for recipe in recipes.values() for c in recipe['physics'].get('colliders',[])):
        capabilities.append('authored_colliders')
    if any(light['properties']['kind']!='point' for light in lights):
        capabilities.append('authored_lights')
    if args.map:
        require(spawn is not None,'map needs one spawn Empty named NC_Spawn or with nc_spawn=true')
        require(all(abs(x)<=1000 for x in spawn),'spawn outside map budget')
        preset = args.id+'.imported'
        world = [{'id':'imported','name':args.name,
                  'room':{'x':16,'y':8,'z':16,'ceiling':False},'objects':[]}]
        json_file(out/'server/worlds.json',world)
    else:
        require(not regions or args.scene, 'static mesh collision regions require --map or --scene')
        preset = None
    manifest = {'id':args.id,'name':args.name,'version':'1.0.0','apiVersion':1,
                'clientEntry':'client/main.lua','dependencies':[],'content':prefab_ids,'capabilities':capabilities}
    json_file(out/'manifest.json',manifest)
    json_file(out/'server/prefabs.json',recipes)
    require((out/'server/prefabs.json').stat().st_size <= 2*1024*1024, 'legacy prefab file exceeds 2 MiB')
    world_profile = None
    if args.global_lighting and world_light is not None:
        peak = max(world_light)
        color = [c/peak for c in world_light] if peak>0 else [1,1,1]
        world_profile = dict(zip(('ambient_r','ambient_g','ambient_b'), color))
        world_profile.update(ambient=min(1,peak))
    positions = [o['position'] for o in objects]
    for region in regions:
        for tri in region['triangles']:
            positions.extend(tri[start:start+3] for start in (0,3,6))
    bounds = [[func(p[axis] for p in positions) for axis in range(3)] for func in (min,max)]
    if args.scene:
        offset = args.at or (0,0,0)
        require(all(bounds[0][axis]+offset[axis]>=-1000 and
                    bounds[1][axis]+offset[axis]<=(4096 if axis==1 else 1000) for axis in range(3)),
                'scene offset places objects or colliders outside the world')
    game_data = {'name':args.name,'objects':objects,'regions':regions,'lights':lights,'ambient':args.ambient,
                 'spawn':spawn,'replace_room':args.map,'preset':preset,'persist':args.map or args.scene,
                 'embedded':args.scene,'origin':args.at or [0,0,0],'bounds':bounds if args.scene else None,
                 'world_profile':world_profile}
    script = 'local imported = '+lua(game_data)+'\n'
    if args.script:
        script += 'local function imported_ready(api)\n'+read_bounded(args.script, MAX_SCRIPT).decode('utf-8-sig')+'\nend\n'
    else:
        script += 'local imported_ready\n'
    script += (TOOL/'runtime.lua').read_text(encoding='utf-8')
    raw = script.encode('utf-8')
    require(len(raw)<=MAX_SCRIPT, 'legacy Lua entry exceeds 64 KiB. Split the scene or decimate collision mesh helpers.')
    (out/'client').mkdir()
    (out/'client/main.lua').write_bytes(raw)
    json_file(out/'objects.json',objects)
    return doc.dependencies, {'objects':len(objects),'unique_models':len({r['world_model'] for r in recipes.values()}),
                              'static_regions':len(regions),'lights':len(lights)}


def run(args):
    begin = time.perf_counter()
    source = args.source.resolve()
    out = args.output.absolute()
    require(source.is_file() and source.suffix.lower() in SUPPORTED, 'expected an existing .blend/.glb/.gltf/.obj')
    require(re.fullmatch(r'[a-z][a-z0-9_]{0,14}',args.id) is not None, 'mod ID must be 1–15 lowercase letters, digits or underscores')
    require(out.name == args.id, f'output folder must be named {args.id} for the legacy mod loader')
    require(not source.is_relative_to(out.resolve()), 'output cannot contain the source')
    require(not out.is_symlink(), 'output directory cannot be a symlink')
    args.name = title(args.name or source.stem,120)
    number(args.light_scale, 0, 1e4, 'light scale')
    number(args.ambient, 0, 1, 'ambient light')
    require(args.scene or args.at is None, '--at requires --scene')
    require(args.scene or not args.global_lighting, '--global-lighting requires --scene')
    for value in args.at or []:
        number(value,-1000,1000,'scene offset')
    if args.metres_per_unit is not None:
        number(args.metres_per_unit,.000001,1000,'metres per unit')
    executable = blender_path(args.blender) if source.suffix.lower() in ('.blend','.obj') else None
    settings = {'bridge':{p.name:digest(p) for p in TOOL.iterdir() if p.suffix in ('.py','.lua')},
                'source':source.name, 'id':args.id, 'name':args.name, 'map':args.map,
                'ambient':args.ambient,'light_scale':args.light_scale,'capabilities':args.capability,
                'scene':args.scene,'at':args.at,'global_lighting':args.global_lighting,
                'metres_per_unit':args.metres_per_unit,
                'script':digest(args.script) if args.script else None,
                'blender': [executable.stat().st_size,executable.stat().st_mtime_ns] if executable else None}
    if out.exists():
        require((out/MARKER).is_file(), 'destination exists and does not belong to this importer')
        report = json.loads((out/MARKER).read_text(encoding='utf-8'))
        if not args.force and report.get('settings')==settings:
            try:
                deps_match = all(digest(local_resource(source.parent,key))==value for key,value in report['dependencies'].items())
                files_match = all(digest(local_resource(out,key))==value for key,value in report['files'].items())
            except (OSError, ImportErrorDetail):
                deps_match = files_match = False
            if deps_match and files_match:
                print(f'[IMPORT] cache hit {out} ({1000*(time.perf_counter()-begin):.1f} ms, Python peak {peak_mib()} MiB, Blender launches 0)')
                return report
    out.parent.mkdir(parents=True,exist_ok=True)
    work_parent = out.parent.parent if out.parent.name.lower()=='mods' else out.parent
    with tempfile.TemporaryDirectory(prefix='.nc-import-',dir=work_parent) as scratch:
        work = Path(scratch)
        stage = work/'mod'
        (stage/'models').mkdir(parents=True)
        canonical, deps, notes, author_scale, blender_peak = canonical_source(source,work,executable)
        resource_deps, stats = compile_mod(canonical,stage,args,notes,args.metres_per_unit or author_scale)
        deps |= {p for p in resource_deps if not p.is_relative_to(work)}
        deps.add(source)
        require(all(path.is_relative_to(source.parent) for path in deps),'source dependency escaped export folder')
        files = {p.relative_to(stage).as_posix():digest(p) for p in stage.rglob('*') if p.is_file()}
        require(sum((stage/p).stat().st_size for p in files)<=480*1024*1024,'mod exceeds resource budget')
        report = {'settings':settings,'dependencies':{p.relative_to(source.parent).as_posix():digest(p) for p in sorted(deps)},
                  'files':files,'stats':stats,'warnings':sorted(set(notes))}
        json_file(stage/MARKER,report)
        backup = None
        if out.exists():
            backup_dir = work_parent/'blender-import-backups'
            backup_dir.mkdir(exist_ok=True)
            backup = backup_dir/f'{out.name}-{uuid4().hex[:8]}'
            os.replace(out,backup)
        try:
            os.replace(stage,out)
        except BaseException:
            if backup:
                os.replace(backup,out)
            raise
    for warning in report['warnings']:
        print('[IMPORT] warning: '+warning)
    if backup:
        print('[IMPORT] previous export saved at '+str(backup))
    print(f'[IMPORT] compiled {out} ({1000*(time.perf_counter()-begin):.1f} ms, Python peak {peak_mib()} MiB, Blender peak {blender_peak} MiB): {stats}')
    return report


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('source',type=Path)
    p.add_argument('--id',required=True)
    p.add_argument('--output',required=True,type=Path)
    p.add_argument('--name')
    mode = p.add_mutually_exclusive_group()
    mode.add_argument('--map',action='store_true',help='Generate a selectable map')
    mode.add_argument('--scene',action='store_true',help='Add a placeable scene to Q Workspace')
    p.add_argument('--at',type=float,nargs=3,metavar=('X','Y','Z'),help='Default insertion offset in game metres')
    p.add_argument('--global-lighting',action='store_true',help='Include directional lights and apply Blender World if this mod owns the lighting profile')
    p.add_argument('--blender')
    p.add_argument('--script',type=Path,help='Project Lua code invoked with local api when the map is ready')
    p.add_argument('--capability',action='append',default=[],help='Declare a legacy capability used by --script')
    p.add_argument('--light-scale',type=float,default=.05,help='Convert glTF light intensity to legacy units')
    p.add_argument('--ambient',type=float,default=.18)
    p.add_argument('--metres-per-unit',type=float,help='Override Blender scene units or the metre default of GLB/glTF')
    p.add_argument('--force',action='store_true')
    return p


if __name__=='__main__':
    p = parser()
    arguments = p.parse_args()
    try:
        run(arguments)
    except (OSError, ValueError, KeyError, IndexError, TypeError, RecursionError, subprocess.TimeoutExpired) as error:
        p.exit(2,f'[IMPORT] {arguments.source}: {error}\n')
