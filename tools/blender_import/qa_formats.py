"""Offline regression for portable GLB/glTF/OBJ, cache and bad inputs."""
from pathlib import Path
import json
import shutil
import subprocess
import sys
import tempfile

from gltf import unpack_glb

tool = Path(__file__).resolve().parent
fixture = Path(sys.argv[1])
work = Path(sys.argv[2])
work.mkdir(parents=True,exist_ok=True)


def invoke(*args, expect=0):
    cmd=[sys.executable,str(tool/'nc_import.py'),*map(str,args)]
    done=subprocess.run(cmd,capture_output=True,text=True,encoding='utf-8',errors='replace')
    output=done.stdout+done.stderr
    assert done.returncode==expect,output
    return output


with tempfile.TemporaryDirectory(prefix='bridge-formats-',dir=work) as tmp:
    root=Path(tmp)
    recipes=json.loads((fixture/'server/prefabs.json').read_text(encoding='utf-8'))
    cube=next(v['world_model'] for v in recipes.values() if v['label']=='Weighted crate')
    glb=root/'cube.glb'
    shutil.copy2(fixture/cube,glb)
    meta, binary=unpack_glb(glb.read_bytes())
    (root/'mesh.bin').write_bytes(binary)
    meta['buffers'][0]['uri']='mesh.bin'
    for i, img in enumerate(meta['images']):
        v=meta['bufferViews'][img['bufferView']]
        start=v.get('byteOffset',0)
        name=f'texture-{i}.png'
        (root/name).write_bytes(binary[start:start+v['byteLength']])
        img.clear()
        img['uri']=name
    gltf=root/'cube.gltf'
    gltf.write_text(json.dumps(meta),encoding='utf-8')
    model=root/'test_cube'
    print(invoke(glb,'--id','test_cube','--output',model).strip())
    assert 'cache hit' in invoke(glb,'--id','test_cube','--output',model)
    gltf_mod=root/'external_cube'
    assert 'compiled' in invoke(gltf,'--id','external_cube','--output',gltf_mod)
    assert 'cache hit' in invoke(gltf,'--id','external_cube','--output',gltf_mod)
    paths=json.loads((gltf_mod/'import-report.json').read_text(encoding='utf-8'))['dependencies']
    assert 'mesh.bin' in paths and any(x.endswith('.png') for x in paths)
    # Trailing unused bytes still identify a changed external dependency.
    with (root/'mesh.bin').open('ab') as dst:
        dst.write(b'1234')
    assert 'compiled' in invoke(gltf,'--id','external_cube','--output',gltf_mod)
    published=(gltf_mod/'manifest.json').read_bytes()
    meta['images'][0]['uri']='%2e%2e/private.png'
    gltf.write_text(json.dumps(meta),encoding='utf-8')
    error=invoke(gltf,'--id','external_cube','--output',gltf_mod,expect=2)
    assert 'unsafe resource' in error and published==(gltf_mod/'manifest.json').read_bytes(),error
    broken=root/'broken.glb'
    broken.write_bytes(b'glTF\0')
    assert 'truncated' in invoke(broken,'--id','broken','--output',root/'broken',expect=2)
    obj=root/'triangle.obj'
    obj.write_text('mtllib triangle.mtl\no Triangle\nv 0 0 0\nv 1 0 0\nv 0 1 0\n'
                   'vt 0 0\nvt 1 0\nvt 0 1\nusemtl Paint\nf 1/1 2/2 3/3\n',encoding='utf-8')
    (root/'triangle.mtl').write_text('newmtl Paint\nKd 0.9 0.3 0.2\nmap_Kd texture-0.png\n',encoding='utf-8')
    assert 'compiled' in invoke(obj,'--id','obj_example','--output',root/'obj_example')
    print('PASS GLB, external glTF, PNG embedding, cache invalidation, traversal, corrupt input, OBJ/MTL')
