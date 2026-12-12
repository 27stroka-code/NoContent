from pathlib import Path
import subprocess,tempfile
from build_world_gi import sdat
root=Path(__file__).resolve().parents[1];sdk=Path(r'C:\VulkanSDK\1.4.357.0\Bin')
for backend in ('glsl410','spirv10'):
 vk=backend=='spirv10';j=sdat((root/'assets/shaders'/f'hdr_tone_{backend}.sdat').read_bytes());st=j['stages'][1]
 decl=('layout(set=0,binding=0,std140) uniform u_hdr {vec4 values;} hdr;\n#define PARAMS hdr.values\nlayout(set=1,binding=16) uniform texture2D u_source;\nlayout(set=1,binding=48) uniform sampler u_source_smp;\n#define SOURCE sampler2D(u_source,u_source_smp)\n' if vk else 'uniform vec4 u_hdr[1];\n#define PARAMS u_hdr[0]\nuniform sampler2D u_source_u_source_smp;\n#define SOURCE u_source_u_source_smp\n')
 source=('#version 450\n' if vk else '#version 410\n')+decl+"""layout(location=0) in vec2 v_texcoord;
layout(location=0) out vec4 frag_color;
vec3 bright(vec2 uv){vec3 c=max(texture(SOURCE,clamp(uv,vec2(0),vec2(1))).rgb,vec3(0));float m=max(c.r,max(c.g,c.b));return c*max(m-1.0,0.0)/max(m,0.0001);}
void main(){
 vec4 sampleColor=texture(SOURCE,v_texcoord);vec2 d=3.0/vec2(textureSize(SOURCE,0));
 vec3 bloom=bright(v_texcoord)*.20;
 bloom+=(bright(v_texcoord+vec2(d.x,0))+bright(v_texcoord-vec2(d.x,0))+bright(v_texcoord+vec2(0,d.y))+bright(v_texcoord-vec2(0,d.y)))*.12;
 bloom+=(bright(v_texcoord+d)+bright(v_texcoord-d)+bright(v_texcoord+vec2(d.x,-d.y))+bright(v_texcoord+vec2(-d.x,d.y)))*.08;
 vec3 c=max(sampleColor.rgb+bloom*.16,vec3(0))*PARAMS.x*2.0;
 c=c*inversesqrt(vec3(1.0)+c*c);c=pow(c,mix(vec3(1.10),vec3(1.30),sqrt(c)));
 float l=dot(c,vec3(.2126,.7152,.0722));float span=max(c.r,max(c.g,c.b))-min(c.r,min(c.g,c.b));
 c=clamp(mix(vec3(l),c,1.0+.55*(1.0-span)*(1.0-max(c.r,max(c.g,c.b)))),vec3(0),vec3(1));
 c=mix(c*12.92,1.055*pow(c,vec3(1./2.4))-.055,greaterThan(c,vec3(.0031308)));
 frag_color=vec4(c,sampleColor.a);
}
"""
 with tempfile.TemporaryDirectory(prefix='nc_post_shader_') as td:
  f=Path(td)/'post.frag';binary=Path(td)/'post.spv';f.write_text(source,encoding='utf-8')
  cmd=[str(sdk/'glslangValidator.exe')]+(['-V','--target-env','vulkan1.0',str(f),'-o',str(binary)] if vk else ['-S','frag',str(f)])
  subprocess.run(cmd,check=True,capture_output=True)
  if vk:subprocess.run([str(sdk/'spirv-val.exe'),'--target-env','vulkan1.0',str(binary)],check=True,capture_output=True);st['bytecode']=binary.read_bytes();st['source']=''
  else:st['source']=source;st['bytecode']=b''
  dest=root/'assets/shaders'/f'hdr_chromatic_{backend}.sdat';dest.write_bytes(sdat(value=j));print('built',dest)



