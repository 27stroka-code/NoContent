"""Opaque textured, vertex-coloured world GLB variants with stable receivers."""
from pathlib import Path
import shutil,subprocess,sys
from build_shadow_receivers import build
root=Path(__file__).resolve().parents[1]
work=root.parent/'NoContent-build/world-model-shaders';work.mkdir(exist_ok=True)
specs=['mesh:Uv1,Puc,Shw,Nor,Vc4,Aop','mesh:Uv1,Puc,Shw,Nor,Vc4,Fog,Aop',
       'mesh:Uv1,Puc,Shw,Nor,Vc4,Mta,Aop','mesh:Uv1,Puc,Shw,Nor,Vc4,Fog,Mta,Aop','depth:Mta']
subprocess.run(['C:/Doriax/doriax-editor-cmd.exe','shaders','--out',str(work),'--backend','opengl,vulkan',*[arg for spec in specs for arg in ['--shader',spec]]],check=True)
paths=[]
for source in work.glob('*.sdat'):
    target=root/'assets/shaders'/source.name;shutil.copy2(source,target);paths.append(target)
build(root,Path('C:/VulkanSDK/1.4.357.0/Bin'),[p for p in paths if 'Shw' in p.name])
from build_shadow_size import build as build_shadow_size
build_shadow_size()
from build_water_surface import build as build_water_surface
build_water_surface()

from build_custom_world_gi import build as build_custom_world_gi
build_custom_world_gi()
subprocess.run([sys.executable,str(root/'tools/build_hdr.py')],check=True)
