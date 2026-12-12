"""Actual GL display shader: floating highlights, exposure and IEC output transfer."""
from pathlib import Path
import sys,numpy as np,moderngl
from build_world_gi import sdat
root=Path(__file__).resolve().parents[1]
ctx=moderngl.create_standalone_context(require=410)
j=sdat((root/'assets/shaders/hdr_tone_glsl410.sdat').read_bytes())
program=ctx.program(vertex_shader=j['stages'][0]['source'],fragment_shader=j['stages'][1]['source'])
vao=ctx.vertex_array(program,[])
values=np.array([0,.0001,.0031308,.18,1,2,4,16,128,1024],dtype='f4')
pixels=np.ones((1,len(values),4),dtype='f4');pixels[0,:,:3]=values[:,None]
texture=ctx.texture((len(values),1),4,pixels.tobytes(),dtype='f4');texture.filter=(moderngl.NEAREST,moderngl.NEAREST);texture.use(0)
program['u_source_u_source_smp'].value=0
target=ctx.texture((len(values),1),4,dtype='f1');fbo=ctx.framebuffer([target]);fbo.use();ctx.viewport=(0,0,len(values),1)
previous=None
for exposure in [.125,1,4]:
    program['u_hdr'].value=(exposure,0,0,0);vao.render(vertices=3)
    actual=np.frombuffer(fbo.read(components=4),dtype=np.uint8).reshape(-1,4)[:,0]/255.
    linear=values*exposure/(1+values*exposure)
    expected=np.where(linear<=.0031308,linear*12.92,1.055*np.power(linear,1/2.4)-.055)
    assert np.max(np.abs(actual-expected))<1.5/255,(exposure,actual,expected)
    assert actual[6]>actual[4] and actual[7]>actual[6],"Highlights clipped before display conversion"
    if previous is not None:assert np.all(actual>=previous),"Exposure is not monotonic"
    previous=actual
print('HDR display GPU: floating 0..1024, 3 exposures, IEC sRGB and highlight retention PASS')
# Every shipped material/sky stage has a reflected, bounded HDR switch on both backends.
for file in list((root/'assets/shaders').glob('mesh_*.sdat'))+list((root/'assets/shaders').glob('sky_*.sdat')):
    shader=sdat(file.read_bytes());ub=[u for u in shader['stages'][1]['uniformBlocks'] if u['name']=='u_nc_colorPipeline']
    assert len(ub)==1 and ub[0]['sizeBytes']==16 and ub[0]['slot']<16,file
print('HDR material/sky GL+SPIR-V reflection PASS')
# Actual raster attenuation function must match the CPU/RT 0.1 m singularity floor.
import re
source=sdat((root/'assets/shaders/mesh_PucNorFog_glsl410.sdat').read_bytes())['stages'][1]['source']
start=source.index('float getRangeAttenuation(');brace=source.index('{',start);end=brace+1;level=1
while level:level+=(source[end]=='{')-(source[end]=='}');end+=1
function=source[start:end]
fragment='#version 410\n#define NC_COLOR vec4(1)\n'+function+'\nlayout(location=0)out vec4 c;void main(){float d=gl_FragCoord.x;float e=120.*getRangeAttenuation(100.,d);c=vec4(e);}'
attenuation=ctx.program(vertex_shader=j['stages'][0]['source'],fragment_shader=fragment)
result=ctx.texture((8,1),4,dtype='f4');output=ctx.framebuffer([result]);output.use();ctx.viewport=(0,0,8,1);ctx.vertex_array(attenuation,[]).render(vertices=3)
measured=np.frombuffer(output.read(components=4,dtype='f4'),dtype='f4').reshape(-1,4)[:,0]
d=np.arange(8,dtype='f4')+.5;expected=120*np.maximum(1-(d/100)**4,0)/np.maximum(.01,d*d)
assert np.allclose(measured,expected,rtol=1e-5),(measured,expected)
print('120 cd point: GPU inverse-square illuminance vs CPU/RT formula PASS')
