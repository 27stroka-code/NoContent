"""Compile the optional native temporal AA pass for GL4.1 and Vulkan."""
from pathlib import Path
import subprocess
from build_world_gi import sdat
root=Path(__file__).resolve().parents[1];sdk=Path('C:/VulkanSDK/1.4.357.0/Bin');work=root.parent/'NoContent-build'/'taa-shaders';work.mkdir(exist_ok=True)
for backend in ['glsl410','spirv10']:
 vk=backend=='spirv10';j=sdat((root/'assets/shaders'/f'blit_{backend}.sdat').read_bytes());j['key']=0x4e435441;st=j['stages'][1];st['name']='taa';st['uniformBlocks']=[dict(name='u_taa',instanceName='taa',set=0,binding=0,slot=0,sizeBytes=160,flattened=1,uniforms=[dict(name='taa.values',type=3,arrayCount=10,offset=0)])];st['textures']=[];st['samplers']=[];st['textureSamplerPairs']=[]
 declarations=('layout(set=0,binding=0,std140) uniform u_taa {vec4 values[10];} taa;\n#define PARAMS taa.values\n' if vk else 'uniform vec4 u_taa[10];\n#define PARAMS u_taa\n')
 for slot,(name,macro) in enumerate([('u_current','CURRENT'),('u_depth','DEPTH'),('u_history','HISTORY'),('u_historyDepth','HISTORY_DEPTH')]):
  smp=name+'_smp';pair=name+'_'+smp;tb=16+slot if vk else slot;sb=48+slot if vk else slot
  st['textures'].append(dict(name=name,set=1 if vk else 0,binding=tb,slot=slot,type=0,samplerType=2));st['samplers'].append(dict(name=smp,set=1 if vk else 0,binding=sb,slot=slot,type=2));st['textureSamplerPairs'].append(dict(name=pair,textureName=name,samplerName=smp,slot=slot))
  declarations+=(f'layout(set=1,binding={tb}) uniform texture2D {name};\nlayout(set=1,binding={sb}) uniform sampler {smp};\n#define {macro} sampler2D({name},{smp})\n' if vk else f'uniform sampler2D {pair};\n#define {macro} {pair}\n')
 source=('#version 450\n' if vk else '#version 410\n')+declarations+'layout(location=0) in vec2 v_texcoord;\nlayout(location=0) out vec4 frag_color;\nlayout(location=1) out vec4 outDepth;\n'+(root/'assets/shaders/color/srgb.glsl').read_text()+'\n'+(root/'assets/shaders/taa/resolve.glsl').read_text();out=work/f'taa_{backend}.frag';out.write_text(source)
 if vk:
  binary=out.with_suffix('.spv');subprocess.run([str(sdk/'glslangValidator.exe'),'-V','--target-env','vulkan1.0',str(out),'-o',str(binary)],check=True);subprocess.run([str(sdk/'spirv-val.exe'),'--target-env','vulkan1.0',str(binary)],check=True);st['bytecode']=binary.read_bytes();st['source']=''
 else:
  subprocess.run([str(sdk/'glslangValidator.exe'),'-S','frag',str(out)],check=True);st['source']=source;st['bytecode']=b''
 (root/'assets/shaders'/f'taa_{backend}.sdat').write_bytes(sdat(value=j));print('Built TAA',backend)
