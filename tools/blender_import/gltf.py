"""Read a bounded glTF document and emit self-contained legacy GLBs."""
import base64
import binascii
import io
import json
import math
from pathlib import Path, PurePosixPath
import struct
from urllib.parse import unquote

from PIL import Image


class ImportErrorDetail(ValueError):
    pass


def require(ok, reason):
    if not ok:
        raise ImportErrorDetail(reason)


MAX_SOURCE = 128 * 1024 * 1024
IDENTITY = (1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.)
FORMATS = {5121: 'B', 5123: 'H', 5125: 'I', 5126: 'f'}
COMPONENTS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}


def read_bounded(path, limit=MAX_SOURCE):
    with Path(path).open('rb') as file:
        raw = file.read(limit + 1)
    require(len(raw) <= limit, f'{path.name}: file limit {limit} bytes')
    return raw


def local_resource(root, uri):
    clean = unquote(uri)
    name = PurePosixPath(clean)
    require(clean and not name.is_absolute() and not any(x in clean for x in ':\\\0?#')
            and name.parts and '..' not in name.parts, f'unsafe resource URI {uri!r}')
    path = root.joinpath(*name.parts).resolve()
    require(path.is_relative_to(root.resolve()), f'resource escapes project: {uri!r}')
    require(path.is_file(), f'missing resource: {uri}')
    return path


def json_document(raw):
    return json.loads(raw, parse_constant=lambda value: require(False, f'invalid JSON constant {value}'))


def unpack_glb(raw):
    require(len(raw) >= 20, 'truncated GLB header')
    magic, version, length = struct.unpack_from('<4sII', raw)
    require(magic == b'glTF' and version == 2 and length == len(raw), 'invalid GLB 2 header or length')
    chunks = {}
    offset = 12
    while offset < length:
        require(offset + 8 <= length, 'truncated GLB chunk header')
        size, kind = struct.unpack_from('<I4s', raw, offset)
        offset += 8
        require(offset + size <= length and size % 4 == 0 and kind not in chunks, 'invalid GLB chunk')
        chunks[kind] = raw[offset:offset+size]
        offset += size
    require(b'JSON' in chunks, 'GLB has no JSON chunk')
    return json_document(chunks[b'JSON']), chunks.get(b'BIN\0')


def pack_glb(data, payload):
    data['buffers'] = [{'byteLength': len(payload)}]
    body = json.dumps(data, ensure_ascii=False, separators=(',', ':'), allow_nan=False).encode('utf-8')
    body += b' ' * (-len(body) % 4)
    payload = bytes(payload) + b'\0' * (-len(payload) % 4)
    require(len(body) <= 2 * 1024 * 1024 and len(body) + len(payload) + 28 <= 16 * 1024 * 1024,
            'generated model exceeds legacy GLB budget (16 MiB, JSON 2 MiB)')
    return (struct.pack('<4sII', b'glTF', 2, 28 + len(body) + len(payload))
            + struct.pack('<I4s', len(body), b'JSON') + body
            + struct.pack('<I4s', len(payload), b'BIN\0') + payload)


def index(items, idx, context):
    require(type(idx) is int and 0 <= idx < len(items), f'{context}: index {idx!r} out of range')
    return items[idx]


def dot(a, b):
    return sum(x*y for x, y in zip(a, b))


def cross(a, b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])


def unit(v):
    length = math.sqrt(dot(v, v))
    require(length > 1e-10, 'zero normal or direction')
    return tuple(x/length for x in v)


def multiply(a, b):
    return tuple(sum(a[row+k*4]*b[k+col*4] for k in range(4)) for col in range(4) for row in range(4))


def xyz(m, value):
    return tuple(sum(m[i+4*k]*value[k] for k in range(3)) for i in range(3))


def node_matrix(node):
    if 'matrix' in node:
        m = tuple(node['matrix'])
        require(len(m) == 16 and tuple(m[i] for i in (3, 7, 11, 15)) == (0, 0, 0, 1),
                'node matrix must be affine')
    else:
        sx, sy, sz = node.get('scale', (1, 1, 1))
        x, y, z, w = unit(node.get('rotation', (0, 0, 0, 1)))
        tx, ty, tz = node.get('translation', (0, 0, 0))
        m = (sx*(1-2*(y*y+z*z)), sx*2*(x*y+z*w), sx*2*(x*z-y*w), 0,
             sy*2*(x*y-z*w), sy*(1-2*(x*x+z*z)), sy*2*(y*z+x*w), 0,
             sz*2*(x*z+y*w), sz*2*(y*z-x*w), sz*(1-2*(x*x+y*y)), 0,
             tx, ty, tz, 1)
    require(all(math.isfinite(x) and abs(x) <= 100000 for x in m), 'invalid node transform')
    return m


class Gltf:
    def __init__(self, path):
        self.path = path.resolve()
        self.dependencies = {self.path}
        raw = read_bounded(self.path)
        if self.path.suffix.lower() == '.glb':
            self.data, binary = unpack_glb(raw)
        else:
            self.data, binary = json_document(raw), None
        require(self.data.get('asset', {}).get('version') == '2.0', 'expected glTF 2.0')
        require(set(self.data.get('extensionsRequired', [])) <= {'KHR_lights_punctual', 'KHR_materials_unlit'},
                'unsupported required glTF extension (decompress Draco/Meshopt before import)')
        self.buffers = []
        specs = self.data.get('buffers', [])
        require(len(specs)<=64 and sum(spec['byteLength'] for spec in specs)<=MAX_SOURCE,
                'source buffer count or total size exceeds budget')
        for i, spec in enumerate(specs):
            data = self.read_uri(spec['uri']) if 'uri' in spec else binary if i == 0 else None
            require(data is not None and 0 <= spec['byteLength'] <= len(data), f'invalid buffer {i}')
            self.buffers.append(memoryview(data)[:spec['byteLength']])
        require(sum(map(len, self.buffers)) <= MAX_SOURCE, 'combined buffer limit')

    def read_uri(self, uri):
        if uri.startswith('data:'):
            header, sep, bits = uri.partition(',')
            require(sep and header.endswith(';base64') and len(bits) <= (MAX_SOURCE*4//3+4),
                    'invalid embedded resource URI')
            return base64.b64decode(bits, validate=True)
        path = local_resource(self.path.parent, uri)
        self.dependencies.add(path)
        return read_bounded(path)

    def view(self, i):
        view = index(self.data.get('bufferViews', []), i, 'bufferView')
        data = index(self.buffers, view['buffer'], 'buffer')
        start, size = view.get('byteOffset', 0), view['byteLength']
        require(0 <= start <= len(data) and 0 <= size <= len(data)-start, 'bufferView exceeds buffer')
        return data[start:start+size], view

    def accessor(self, idx):
        spec = index(self.data.get('accessors', []), idx, 'accessor')
        require('bufferView' in spec and 'sparse' not in spec, 'sparse or implicit accessors are unsupported')
        dtype, dims = FORMATS.get(spec['componentType']), COMPONENTS.get(spec['type'])
        require(dtype and dims, f'accessor {idx}: unsupported type or component type')
        record = struct.Struct('<' + dtype*dims)
        data, view = self.view(spec['bufferView'])
        stride, offset, n = view.get('byteStride', record.size), spec.get('byteOffset', 0), spec['count']
        require(0 < n <= 200000 and 0 <= offset <= len(data) and record.size <= stride <= 256
                and (n-1)*stride + record.size <= len(data)-offset, f'accessor {idx} exceeds its view')
        values = [record.unpack_from(data, offset+i*stride) for i in range(n)]
        if dtype == 'f':
            require(all(math.isfinite(x) and abs(x) <= 1e8 for row in values for x in row),
                    f'accessor {idx} has invalid float')
        return spec, values

    def image(self, idx):
        spec = index(self.data.get('images', []), idx, 'image')
        data = self.read_uri(spec['uri']) if 'uri' in spec else bytes(self.view(spec['bufferView'])[0])
        require(len(data) <= 16 * 1024 * 1024, 'image exceeds compressed size budget')
        return data

    def walk(self, metres_per_unit=1.0):
        scenes = self.data.get('scenes', [])
        scene = index(scenes, self.data.get('scene', 0), 'scene')
        nodes = self.data.get('nodes', [])
        require(len(nodes) <= 4096, 'scene exceeds 4096 nodes')
        seen = set()

        def visit(idx, parent, trail):
            node = index(nodes, idx, 'node')
            require(idx not in seen and len(trail) < 64, 'cycle, repeated child, or excessive nesting')
            seen.add(idx)
            name = node.get('name', f'Node_{idx}')
            require(isinstance(name, str) and len(name.encode('utf-8')) <= 512, 'invalid node name')
            trail = (*trail, name)
            transform = multiply(parent, node_matrix(node))
            yield idx, node, transform, trail
            for child in node.get('children', []):
                yield from visit(child, transform, trail)

        base = tuple(metres_per_unit if i in (0,5,10) else x for i,x in enumerate(IDENTITY))
        for root in scene['nodes']:
            yield from visit(root, base, ())


class LegacyMesh:
    def __init__(self, source, warn):
        self.source, self.warn = source, warn
        self.data = {'asset': {'version': '2.0', 'generator': 'NoContent Blender bridge'},
                     'scene': 0, 'scenes': [{'nodes': [0]}],
                     'bufferViews': [], 'accessors': [], 'materials': [],
                     'images': [], 'textures': [], 'samplers': []}
        self.payload = bytearray()
        self.textures = {}
        self.materials = {}
        self.total_components = 0
        self.min = [math.inf]*3
        self.max = [-math.inf]*3
        self.triangles = []
        self.hull_points = set()

    def append_view(self, data, target=None):
        require(len(self.payload)+len(data)+4<=16*1024*1024, 'generated GLB binary exceeds 16 MiB')
        self.payload.extend(b'\0' * (-len(self.payload) % 4))
        views = self.data['bufferViews']
        views.append({'buffer': 0, 'byteOffset': len(self.payload), 'byteLength': len(data)})
        if target:
            views[-1]['target'] = target
        self.payload.extend(data)
        return len(views)-1

    def append_accessor(self, spec, rows, target, bounds=False):
        self.total_components += len(rows)*len(rows[0])
        require(self.total_components <= 2000000, 'decoded component budget exceeded')
        rec = struct.Struct('<'+FORMATS[spec['componentType']]*len(rows[0]))
        view = self.append_view(b''.join(rec.pack(*row) for row in rows), target)
        item = {k: spec[k] for k in ('componentType','type','normalized') if k in spec}
        item.update(bufferView=view, count=len(rows))
        if bounds:
            item['min'] = list(map(min, zip(*rows)))
            item['max'] = list(map(max, zip(*rows)))
            for i in range(3):
                self.min[i] = min(self.min[i], item['min'][i])
                self.max[i] = max(self.max[i], item['max'][i])
        self.data['accessors'].append(item)
        return len(self.data['accessors'])-1

    def texture(self, idx, factor=None):
        key = idx, tuple(factor) if factor is not None else None
        if key in self.textures:
            return self.textures[key]
        if idx is None:
            img = Image.new('RGBA', (1, 1), (255, 255, 255, 255))
            spec = {}
        else:
            spec = index(self.source.data.get('textures', []), idx, 'texture')
            require('source' in spec, 'texture uses an unsupported image-source extension')
            with Image.open(io.BytesIO(self.source.image(spec['source']))) as decoded:
                require(1 <= decoded.width <= 2048 and 1 <= decoded.height <= 2048, 'texture limit is 2048×2048')
                img = decoded.convert('RGBA')
        if factor is not None:
            def srgb(x):
                return (12.92*x if x <= .0031308 else 1.055*x**(1/2.4)-.055)

            def linear(x):
                return x/12.92 if x <= .04045 else ((x+.055)/1.055)**2.4

            channels = img.split()
            color = [channels[i].point([round(255*srgb(linear(k/255)*factor[i])) for k in range(256)])
                     for i in range(3)]
            img = Image.merge('RGBA', (*color, channels[3]))
        png = io.BytesIO()
        img.save(png, format='PNG', compress_level=5)
        images, textures, samplers = (self.data[k] for k in ('images','textures','samplers'))
        tex = {'source': len(images)}
        images.append({'mimeType': 'image/png', 'bufferView': self.append_view(png.getvalue())})
        if 'sampler' in spec:
            original = index(self.source.data.get('samplers', []), spec['sampler'], 'sampler')
            sampler = {k:v for k,v in original.items() if k in ('magFilter','minFilter','wrapS','wrapT')}
            if sampler not in samplers:
                samplers.append(sampler)
            tex['sampler'] = samplers.index(sampler)
        self.textures[key] = len(textures)
        textures.append(tex)
        return self.textures[key]

    def material(self, idx, has_uv):
        key = idx, has_uv
        if key in self.materials:
            return self.materials[key]
        original = index(self.source.data.get('materials', []), idx, 'material') if idx is not None else {}
        out = {k:original[k] for k in ('name','doubleSided','alphaMode','alphaCutoff','emissiveFactor') if k in original}
        require(out.get('alphaMode', 'OPAQUE') in ('OPAQUE','MASK','BLEND'), 'invalid alpha mode')
        extensions = original.get('extensions', {})
        if 'KHR_materials_unlit' in extensions:
            out['extensions'] = {'KHR_materials_unlit': {}}
            self.data['extensionsUsed'] = ['KHR_materials_unlit']
        for name in sorted(set(extensions)-{'KHR_materials_unlit'}):
            self.warn(f"{original.get('name', idx)}: ignored material extension {name}")
        pbr = original.get('pbrMetallicRoughness', {})
        out_pbr = {k:pbr[k] for k in ('metallicFactor','roughnessFactor') if k in pbr}
        factor = pbr.get('baseColorFactor', [1.,1.,1.,1.])
        require(len(factor) == 4 and all(0 <= x <= 1 for x in factor), 'invalid baseColorFactor')
        out_pbr['baseColorFactor'] = [1.,1.,1.,factor[3]]

        def copy_texture(section, dest, name):
            if name not in section:
                return
            require(has_uv, f'{name} requires mesh UVs')
            value = section[name]
            require(not value.get('extensions'), f'{name}: bake texture transforms before export')
            require(value.get('texCoord',0) in (0,1), f'{name}: only UV0/UV1 supported')
            tint = factor[:3] if name == 'baseColorTexture' else None
            dest[name] = {k:value[k] for k in ('texCoord','scale','strength') if k in value}
            dest[name]['index'] = self.texture(value['index'], tint)

        for name in ('baseColorTexture','metallicRoughnessTexture'):
            copy_texture(pbr, out_pbr, name)
        for name in ('normalTexture','emissiveTexture','occlusionTexture'):
            copy_texture(original, out, name)
        if 'baseColorTexture' not in out_pbr and factor[:3] != [1,1,1]:
            out_pbr['baseColorTexture'] = {'index': self.texture(None, factor[:3])}
        out['pbrMetallicRoughness'] = out_pbr
        self.materials[key] = len(self.data['materials'])
        self.data['materials'].append(out)
        return self.materials[key]

    def build(self, node, matrix, label, collision_triangles=False, hull_points=False):
        mesh = index(self.source.data.get('meshes', []), node['mesh'], 'mesh')
        x, y, z = (matrix[i:i+3] for i in (0,4,8))
        inverse_columns = [cross(y,z), cross(z,x), cross(x,y)]
        determinant = dot(x, inverse_columns[0])
        require(abs(determinant) > 1e-10, 'zero or singular scale')
        flip = determinant < 0
        normal_matrix = [tuple(v/determinant for v in col) for col in inverse_columns]
        primitives = mesh['primitives']
        require(0 < len(primitives) <= 16, 'legacy renderer accepts 1–16 primitives per mesh')
        out = []
        for primitive in primitives:
            require(primitive.get('mode',4) == 4 and not primitive.get('extensions'), 'expected uncompressed triangles')
            require(not primitive.get('targets') and 'skin' not in node, 'animated/deforming geometry requires an authored static export')
            attributes = primitive['attributes']
            known = ('POSITION','NORMAL','TANGENT','TEXCOORD_0','TEXCOORD_1','COLOR_0')
            require(set(attributes) <= set(known), 'unsupported vertex attributes')
            position_spec, source_pos = self.source.accessor(attributes['POSITION'])
            require(position_spec['type']=='VEC3' and position_spec['componentType']==5126, 'POSITION must be FLOAT VEC3')
            points = [xyz(matrix, p) for p in source_pos]
            if hull_points:
                self.hull_points.update(points)
                require(len(self.hull_points)<=16000, 'convex source exceeds 16000 points. Use a low-poly collider helper.')
            if 'indices' in primitive:
                spec, rows = self.source.accessor(primitive['indices'])
                require(spec['type']=='SCALAR' and spec['componentType'] in (5121,5123,5125), 'invalid triangle index type')
                ids = [row[0] for row in rows]
            else:
                ids = list(range(len(points)))
            require(ids and len(ids)%3 == 0 and all(0 <= i < len(points) for i in ids), 'triangle indices out of range')
            if flip:
                for i in range(0,len(ids),3):
                    ids[i+1], ids[i+2] = ids[i+2], ids[i+1]
            if collision_triangles:
                self.triangles.extend([points[ids[i]]+points[ids[i+1]]+points[ids[i+2]] for i in range(0,len(ids),3)])
            attrs = {'POSITION':self.append_accessor(position_spec, points,34962,True)}
            mat = index(self.source.data.get('materials',[]),primitive['material'],'material') if 'material' in primitive else {}
            for kind in known[1:]:
                if kind not in attributes:
                    continue
                if kind=='TANGENT' and 'normalTexture' not in mat:
                    continue
                spec, rows = self.source.accessor(attributes[kind])
                require(len(rows)==len(points), f'{kind} count differs from POSITION')
                if kind == 'NORMAL':
                    require(spec['type']=='VEC3' and spec['componentType']==5126, 'invalid NORMAL')
                    rows = [unit(tuple(sum(normal_matrix[k][i]*v[k] for k in range(3)) for i in range(3))) for v in rows]
                elif kind == 'TANGENT':
                    require(spec['type']=='VEC4' and spec['componentType']==5126, 'invalid TANGENT')
                    rows = [(*unit(xyz(matrix,v[:3])), -v[3] if flip else v[3]) for v in rows]
                elif kind=='COLOR_0':
                    require(spec['type'] in ('VEC3','VEC4'), 'invalid COLOR_0')
                    denom = {5121:255,5123:65535,5126:1}.get(spec['componentType'])
                    require(denom and (denom==1 or spec.get('normalized')), 'invalid vertex color component')
                    rows = [tuple(x/denom for x in row)+(1.,)*(4-len(row)) for row in rows]
                    spec = {'type':'VEC4','componentType':5126}
                attrs[kind] = self.append_accessor(spec, rows,34962)
            if 'NORMAL' not in attrs:
                sums = [[0.]*3 for _ in points]
                for i in range(0,len(ids),3):
                    a,b,c = (points[j] for j in ids[i:i+3])
                    n = cross(tuple(y-x for x,y in zip(a,b)),tuple(y-x for x,y in zip(a,c)))
                    for j in ids[i:i+3]:
                        sums[j] = [x+y for x,y in zip(sums[j],n)]
                normals = [unit(x) if dot(x,x)>1e-20 else (0.,1.,0.) for x in sums]
                attrs['NORMAL'] = self.append_accessor({'type':'VEC3','componentType':5126},normals,34962)
            if 'COLOR_0' not in attrs:
                attrs['COLOR_0'] = self.append_accessor({'type':'VEC4','componentType':5126},[(1.,1.,1.,1.)]*len(points),34962)
            if 'TEXCOORD_0' not in attrs:
                uv = {'type':'VEC2','componentType':5126}
                attrs['TEXCOORD_0'] = self.append_accessor(uv, [(0.,0.)]*len(points),34962)
            index_spec = {'type':'SCALAR','componentType':5123 if max(ids)<65536 else 5125}
            material = self.material(primitive.get('material'), 'TEXCOORD_0' in attributes)
            out.append({'attributes': attrs,'indices':self.append_accessor(index_spec,[(i,) for i in ids],34963),
                        'material':material})
        self.data['nodes'] = [{'name':label,'mesh':0}]
        self.data['meshes'] = [{'name':mesh.get('name',label),'primitives':out}]
        return pack_glb(self.data,self.payload)
