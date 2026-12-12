"""Optional water effect for the stock lit GLB paths; existing materials default off."""
from pathlib import Path
import re,subprocess
from build_world_gi import sdat

def patch_water_surface(source, data, vk, common):
    stage=data['stages'][1]
    eye=re.search(r'vec3 toEye\s*=\s*([^;]+?)\s*-\s*v_position;',source).group(1)
    slot=max(u['slot'] for st in data['stages'] for u in st['uniformBlocks'])+1
    assert slot<16
    declaration=(f'layout(set=0,binding={slot},std140) uniform u_nc_surface {{vec4 value;}} ncSurface;\n#define NC_SURFACE ncSurface.value\n' if vk else 'uniform vec4 u_nc_surface[1];\n#define NC_SURFACE u_nc_surface[0]\n')
    declaration+=f'#define NC_EYE ({eye})\n'
    at=source.index('\n')+1;source=source[:at]+declaration+source[at:]
    at=source.index('vec2 getBaseColorUV(');source=source[:at]+common+'\n'+source[at:]
    assert source.count('info.n = n;')==1
    source=source.replace('info.n = n;','info.n = ncWaterNormal(n,v_position,NC_EYE);')
    source=source.replace('vec3 n = normalInfo.n;','vec3 n = normalInfo.n;\n    baseColor.w=ncWaterAlpha(baseColor.w,v_position,NC_EYE,n);')
    source=re.sub(r'(float f0_ior\s*=\s*)([^;]+);',r'\1NC_SURFACE.x>.5?.0204:\2;',source)
    anchor='materialInfo.alphaRoughness = materialInfo.perceptualRoughness * materialInfo.perceptualRoughness;'
    assert anchor in source
    source=source.replace(anchor,'if(NC_SURFACE.x>.5)materialInfo.perceptualRoughness=mix(.68,.11,ncWaterDetail(v_position,NC_EYE));\n    '+anchor)
    anchor='vec3 color = (f_emissive + f_diffuse) + f_specular;';assert anchor in source
    source=source.replace(anchor,anchor+'\n    color=ncWaterRadiance(color,v_position,NC_EYE,n);')
    stage['uniformBlocks'].append(dict(name='u_nc_surface',instanceName='ncSurface',set=0,binding=slot,slot=slot,sizeBytes=16,flattened=1,uniforms=[dict(name='ncSurface.value',type=3,arrayCount=1,offset=0)]))
    return source

def build():
    root=Path(__file__).resolve().parents[1];sdk=Path('C:/VulkanSDK/1.4.357.0/Bin')
    work=root.parent/'NoContent-build/water-surface-shaders';work.mkdir(exist_ok=True)
    backup=root.parent/'NoContent-backups/water-distance-20261025/source/assets/shaders';backup.mkdir(parents=True,exist_ok=True)
    common=(root/'assets/shaders/surfaces/water.glsl').read_text(encoding='utf-8')
    count=0
    for path in sorted((root/'assets/shaders').glob('mesh_Uv1PucNor*.sdat')):
        raw=path.read_bytes();data=sdat(raw);stage=data['stages'][1];base=work/('base-'+path.name)
        if any(u['name']=='u_nc_surface' for u in stage['uniformBlocks']):
            if not base.exists():base.write_bytes((backup/path.name).read_bytes())
            data=sdat(base.read_bytes());stage=data['stages'][1]
        else:
            base.write_bytes(raw)
            if not (backup/path.name).exists():(backup/path.name).write_bytes(raw)
        vk=data['lang']==3;file=work/(path.stem+'.frag');binary=file.with_suffix('.spv')
        if vk:
            binary.write_bytes(stage['bytecode']);subprocess.run([str(sdk/'spirv-cross.exe'),str(binary),'--vulkan-semantics','--version','450','--output',str(file)],check=True,capture_output=True)
            source=file.read_text(encoding='utf-8')
        else:source=stage['source']
        source=patch_water_surface(source,data,vk,common)
        file.write_text(source,encoding='utf-8')
        if vk:
            subprocess.run([str(sdk/'glslangValidator.exe'),'-V','--target-env','vulkan1.0',str(file),'-o',str(binary)],check=True,capture_output=True)
            subprocess.run([str(sdk/'spirv-val.exe'),'--target-env','vulkan1.0',str(binary)],check=True,capture_output=True)
            stage['source']='';stage['bytecode']=binary.read_bytes()
        else:
            subprocess.run([str(sdk/'glslangValidator.exe'),'-S','frag',str(file)],check=True,capture_output=True);stage['source']=source
        path.write_bytes(sdat(value=data));count+=1;print('Built water surface:',path.name)
    print('Water shader variants:',count)

if __name__=='__main__':build()
