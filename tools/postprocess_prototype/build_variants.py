from pathlib import Path
import subprocess
root=Path(__file__).parent
sdk=Path(r'C:\VulkanSDK\1.4.357.0\Bin')
out=root/'compiled';out.mkdir(exist_ok=True)
bloom=(root/'bloom.glsl').read_text(encoding='utf-8');grade=(root/'grade.glsl').read_text(encoding='utf-8')
# VK separate texture/sampler bindings follow the existing NoContent HDR SDAT convention.
for backend in ('gl','vk'):
 vk=backend=='vk'
 prefix=('#version 450\nlayout(set=0,binding=0,std140) uniform Params { vec4 values; } params;\nlayout(set=1,binding=16) uniform texture2D sourceImage;\nlayout(set=1,binding=48) uniform sampler sourceSampler;\nlayout(set=1,binding=17) uniform texture2D bloomImage;\nlayout(set=1,binding=49) uniform sampler bloomSampler;\n#define SOURCE sampler2D(sourceImage,sourceSampler)\n#define BLOOM sampler2D(bloomImage,bloomSampler)\n#define PARAMS params.values\n' if vk else '#version 410\nuniform vec4 u_params;\nuniform sampler2D u_source;\nuniform sampler2D u_bloom;\n#define SOURCE u_source\n#define BLOOM u_bloom\n#define PARAMS u_params\n')
 shared='layout(location=0) in vec2 uv;\nlayout(location=0) out vec4 fragColor;\n'
 stages={'extract':bloom+'\nvoid main(){fragColor=vec4(nc_bright(texture(SOURCE,uv).rgb,PARAMS.x,PARAMS.y),1);}',
 'blur':bloom.replace('sampler2D source, vec2 uv','vec2 uv').replace('texture(source,','texture(SOURCE,')+'\nvoid main(){fragColor=vec4(nc_blur(uv,PARAMS.xy),1);}',
 'display':grade+'\nvoid main(){vec4 c=texture(SOURCE,uv);vec3 bloom=texture(BLOOM,uv).rgb*PARAMS.w;fragColor=vec4(nc_grade(c.rgb+bloom,PARAMS.x,PARAMS.y,PARAMS.z),c.a);}' }
 for name,body in stages.items():
  f=out/(name+'_'+backend+'.frag');f.write_text(prefix+shared+body,encoding='utf-8')
  cmd=[str(sdk/'glslangValidator.exe')]
  if vk:cmd+=['-V','--target-env','vulkan1.0',str(f),'-o',str(f.with_suffix('.spv'))]
  else:cmd+=['-S','frag',str(f)]
  subprocess.run(cmd,check=True,capture_output=True)
  if vk:subprocess.run([str(sdk/'spirv-val.exe'),'--target-env','vulkan1.0',str(f.with_suffix('.spv'))],check=True,capture_output=True)
  print('PASS',backend,name)
