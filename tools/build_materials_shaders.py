"""Add normal-map and alpha-mask variants through the existing Doriax/GI/HDR tools.
Existing shipped variants are never overwritten. Engine sources stay untouched.
"""
from pathlib import Path
import itertools,json,os,shutil,subprocess,sys
from build_world_gi import build_mesh,run
from build_shadow_receivers import build as build_receivers

def main():
    root=Path(__file__).resolve().parents[1];sdk=Path('C:/VulkanSDK/1.4.357.0/Bin')
    work=root.parent/'NoContent-build/materials-shaders';work.mkdir(parents=True,exist_ok=True)
    existing={p.name for p in (root/'assets/shaders').glob('*.sdat')}
    specs=[]
    for uv,normal,tangent,color,shadow,fog,alpha in itertools.product((False,True),(False,True),(False,True),(False,True),(False,True),(False,True),('', 'Aop','Ams')):
        if not normal and (tangent or alpha!='Ams'):continue
        if normal and not uv:continue
        flags=['Puc','Nor']
        if uv:flags+=['Uv1']
        if normal:flags+=['Nmp']
        if tangent:flags+=['Tan']
        if color:flags+=['Vc4']
        if shadow:flags+=['Shw']
        if fog:flags+=['Fog']
        if alpha:flags+=[alpha]
        specs.append('mesh:'+','.join(flags))
    specs+=['depth:Ams','depth:Tex,Ams','gbuffer:Mrt','gbuffer:Bct,Mrt','gbuffer:Nor,Mrt','gbuffer:Bct,Nor,Mrt']
    run('C:/Doriax/doriax-editor-cmd.exe','shaders','--out',work,'--backend','opengl,vulkan',*[arg for spec in specs for arg in ('--shader',spec)])
    paths=[p for p in work.glob('*.sdat') if p.name not in existing]
    if not paths:print('Materials shader variants already installed');return
    mesh=[p for p in paths if p.name.startswith('mesh_')]
    build_mesh(root,work,sdk,mesh)
    for p in paths:
        if not p.name.startswith('mesh_'):shutil.copyfile(p,root/'assets/shaders'/p.name)
    if any(p.name.startswith('depth_') for p in paths):
        from build_shadow_size import build as build_depth
        build_depth()
    shadow=[root/'assets/shaders'/p.name for p in paths if 'Shw' in p.name]
    if shadow:build_receivers(root,sdk,shadow)
    if mesh:
        env=dict(os.environ,NC_SHADER_FILTER=json.dumps([p.name for p in mesh]))
        subprocess.run([sys.executable,str(root/'tools/build_hdr.py')],env=env,check=True,capture_output=True)
    receipt=root.parent/'NoContent-build/materials-shaders.json'
    previous=json.loads(receipt.read_text())['new_variants'] if receipt.exists() else []
    receipt.write_text(json.dumps({'new_variants':sorted(set(previous+[p.name for p in paths]))},indent=2))
    print('Materials Lib: added',len(paths),'validated OpenGL/Vulkan normal/alpha shader variants')

if __name__=='__main__':main()
