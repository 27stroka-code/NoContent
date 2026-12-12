"""Compile native shadow-marched atmospheric sun scattering for GL4.1/Vulkan."""
from pathlib import Path
import subprocess
from build_world_gi import sdat
root=Path(__file__).resolve().parents[1];sdk=Path('C:/VulkanSDK/1.4.357.0/Bin')
work=root.parent/'NoContent-build/sun-shafts-shaders';work.mkdir(exist_ok=True)
for backend in ['glsl410','spirv10']:
    vk=backend=='spirv10';j=sdat((root/f'assets/shaders/blit_{backend}.sdat').read_bytes());j['key']=0x4e435358
    st=j['stages'][1];st['name']='sun_shafts';st['uniformBlocks']=[dict(name='u_atmosphere',instanceName='atmosphere',set=0,binding=0,slot=0,sizeBytes=352,flattened=1,uniforms=[dict(name='atmosphere.values',type=3,arrayCount=22,offset=0)])]
    st['textures']=[];st['samplers']=[];st['textureSamplerPairs']=[]
    declarations=('layout(set=0,binding=0,std140) uniform u_atmosphere {vec4 values[22];} atmosphere;\n#define PARAMS atmosphere.values\n#define IS_VULKAN\n' if vk else 'uniform vec4 u_atmosphere[22];\n#define PARAMS u_atmosphere\n')
    for slot,(name,macro) in enumerate([('u_current','CURRENT'),('u_depth','DEPTH'),('u_sunShadow','SHADOW'),('u_volume','VOLUME'),('u_casterSize','CASTER_SIZE'),('u_lightReach','LIGHT_REACH'),('u_lightIds','LIGHT_IDS'),('u_receiverIds','RECEIVER_IDS')]):
        comparison=slot==2;sampler=name+'_smp';pair=name+'_'+sampler;tb=16+slot if vk else slot;sb=48+slot if vk else slot
        st['textures'].append(dict(name=name,set=1 if vk else 0,binding=tb,slot=slot,type=0,samplerType=3 if comparison else 2))
        st['samplers'].append(dict(name=sampler,set=1 if vk else 0,binding=sb,slot=slot,type=0 if comparison else 2))
        st['textureSamplerPairs'].append(dict(name=pair,textureName=name,samplerName=sampler,slot=slot))
        sampler_type='sampler2DShadow' if comparison else 'sampler2D'
        declarations+=(f'layout(set=1,binding={tb}) uniform texture2D {name};\nlayout(set=1,binding={sb}) uniform {"samplerShadow" if comparison else "sampler"} {sampler};\n#define {macro} {sampler_type}({name},{sampler})\n' if vk else f'uniform {sampler_type} {pair};\n#define {macro} {pair}\n')
    source=('#version 450\n' if vk else '#version 410\n')+declarations+'layout(location=0) in vec2 v_texcoord;\nlayout(location=0) out vec4 frag_color;\n'+(root/'tools/postprocess_prototype/sun_shafts_hdr.glsl').read_text()
    path=work/f'sun_shafts_{backend}.frag';path.write_text(source)
    if vk:
        binary=path.with_suffix('.spv');subprocess.run([str(sdk/'glslangValidator.exe'),'-V','--target-env','vulkan1.0',str(path),'-o',str(binary)],check=True)
        subprocess.run([str(sdk/'spirv-val.exe'),'--target-env','vulkan1.0',str(binary)],check=True);st['bytecode']=binary.read_bytes();st['source']=''
    else:
        subprocess.run([str(sdk/'glslangValidator.exe'),'-S','frag',str(path)],check=True);st['source']=source;st['bytecode']=b''
    (root/f'assets/shaders/sun_shafts_hdr_{backend}.sdat').write_bytes(sdat(value=j));print('Built sun scattering',backend)

