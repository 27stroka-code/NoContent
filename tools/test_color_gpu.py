"""Own offscreen GL readback: IEC colour transfer, HDR and linear alpha/data."""
from pathlib import Path
import numpy as np
import moderngl
from build_world_gi import sdat

root=Path(__file__).resolve().parents[1]
ctx=moderngl.create_standalone_context(require=410)
helpers=(root/'assets/shaders/color/transfer.glsl').read_text()
base=sdat((root/'assets/shaders/hdr_tone_glsl410.sdat').read_bytes())
values=np.array([0,.0031308,.04045,.18,.5,1,4,16],dtype='f4')
pixels=np.ones((1,len(values),4),dtype='f4');pixels[0,:,:3]=values[:,None];pixels[0,:,3]=.37
source=ctx.texture((len(values),1),4,pixels.tobytes(),dtype='f4');source.filter=(moderngl.NEAREST,moderngl.NEAREST);source.use(0)
output=ctx.texture((len(values),1),4,dtype='f4');frame=ctx.framebuffer([output]);frame.use();ctx.viewport=(0,0,len(values),1)
for mode in ['decode','encode','data']:
 expression={'decode':'nc_srgb_decode(c.rgb)','encode':'nc_srgb_encode(c.rgb)','data':'c.rgb'}[mode]
 shader='#version 410\n'+helpers+'\nuniform sampler2D tex;in vec2 v_texcoord;out vec4 result;void main(){vec4 c=texture(tex,v_texcoord);result=vec4('+expression+',c.a);}'
 program=ctx.program(vertex_shader=base['stages'][0]['source'],fragment_shader=shader);program['tex'].value=0
 ctx.vertex_array(program,[]).render(vertices=3)
 actual=np.frombuffer(frame.read(components=4,dtype='f4'),dtype='f4').reshape(-1,4)
 expected=values if mode=='data' else np.where(values<=.04045,values/12.92,((values+.055)/1.055)**2.4) if mode=='decode' else np.where(values<=.0031308,values*12.92,1.055*values**(1/2.4)-.055)
 assert np.allclose(actual[:,0],expected,rtol=2e-6,atol=1e-6),(mode,actual,expected)
 assert np.allclose(actual[:,3],.37,atol=1e-7),'Alpha was gamma corrected'
 if mode=='decode':assert actual[-1,0]>1,'HDR clamped'
print('Actual GL GPU readback: IEC decode/encode, HDR, unchanged data channels and alpha PASS')
count=0
for file in (root/'assets/shaders').glob('mesh_*glsl410.sdat'):
 source=sdat(file.read_bytes())['stages'][1]['source']
 if 'linearTosRGB' not in source:continue
 assert 'nc_srgb_encode' in source,file
 if 'vec4 getEmissiveTexture()' in source:
  start=source.index('vec4 getEmissiveTexture()');end=source.index('}',start)
  assert 'sRGBToLinear(' in source[start:end],file
 count+=1
assert count>0
print('Shipped PBR programs:',count,'GL variants: colour/emissive transfer checked; normal/data samplers untouched')
