"""Complete the stock instanced-box layout used by a collision-free water marker.
Uses the existing renderer shader builders; introduces no new shading model.
"""
import json
import os
import subprocess
import sys
from pathlib import Path
from build_world_gi import build_mesh, run


def main():
    root = Path(__file__).resolve().parents[1]
    names = ['mesh_PucNorVc4Ist_glsl410.sdat', 'mesh_PucNorVc4Ist_spirv10.sdat']
    if all((root / 'assets/shaders' / name).exists() for name in names):
        print('Stock instanced layout already present')
        return
    work = root.parent / 'NoContent-build/physics-demo-shaders'
    work.mkdir(parents=True, exist_ok=True)
    sdk = Path('C:/VulkanSDK/1.4.357.0/Bin')
    run('C:/Doriax/doriax-editor-cmd.exe', 'shaders', '--out', work,
        '--backend', 'opengl,vulkan', '--shader', 'mesh:Puc,Nor,Vc4,Ist')
    build_mesh(root, work, sdk, [work / name for name in names])
    env = dict(os.environ, NC_SHADER_FILTER=json.dumps(names))
    subprocess.run([sys.executable, str(root / 'tools/build_hdr.py')], env=env, check=True)
    print('Added two stock GL/Vulkan instanced shader variants')


if __name__ == '__main__':
    main()
