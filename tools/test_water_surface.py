"""Execute the actual optional water GLSL; verify distance LOD and optical cues."""
from pathlib import Path
import json
import moderngl
import numpy as np

ctx=moderngl.create_standalone_context(require=410)
source=(Path(__file__).resolve().parents[1]/'assets/shaders/surfaces/water.glsl').read_text(encoding='utf-8')
vertex='''#version 410
out vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0,1);}'''
fragment='''#version 410
in vec2 uv;layout(location=0)out vec4 color;uniform vec4 settings;uniform vec3 eye;uniform int mode;
#define NC_SURFACE settings
'''+source+'''
void main(){vec3 p=vec3((uv.x-.5)*2.,0,(uv.y-.5)*2.);vec3 n=ncWaterNormal(vec3(0,1,0),p,eye);
if(mode==0)color=vec4(n,ncWaterAlpha(.58,p,eye,n));
else if(mode==1)color=vec4(ncWaterDetail(vec3(0),eye));
else if(mode==2)color=vec4(ncWaterRadiance(vec3(.1,.2,.3),p,eye,n),1.);
else color=vec4(ncWaterAlpha(.58,vec3(0),eye,vec3(0,1,0)));}
'''
program=ctx.program(vertex_shader=vertex,fragment_shader=fragment);vao=ctx.vertex_array(program,[])
target=ctx.texture((96,96),4,dtype='f4');fbo=ctx.framebuffer([target]);fbo.use()
def render(eye,enabled=1,time=1.25,mode=0):
    program['settings'].value=(enabled,time,2,22);program['eye'].value=eye;program['mode'].value=mode;vao.render(vertices=3)
    return np.frombuffer(fbo.read(components=4,dtype='f4'),dtype='f4').reshape(96,96,4)
distances=[1,6,12,18,25];waves=[];alpha=[]
for distance in distances:
    image=render((0,distance,0));waves.append(float(image[:,:,[0,2]].std()));alpha.append(float(image[:,:,3].mean()))
assert all(a>b for a,b in zip(waves,waves[1:])),waves
assert waves[0]>.012 and waves[-1]<1e-7,'Near ripples or calm distant water are missing'
assert alpha[0]<alpha[-1]-.25 and alpha[-1]>.7,'Near transparency does not transition toward the graphic distant surface'
assert np.abs(render((0,1,0),time=1)-render((0,1,0),time=2)).mean()>.003,'Near water does not animate'
disabled=render((0,1,0),enabled=0);assert np.max(abs(disabled[:,:,:3]-[0,1,0]))<1e-6
assert abs(disabled[:,:,3]-.58).max()<1e-6,'Disabled water alters ordinary alpha'
assert np.max(abs(render((0,1,0),enabled=0,mode=2)[:,:,:3]-[.1,.2,.3]))<1e-6,'Non-water colour changed'
above=float(render((0,1.9,0),mode=3)[0,0,0]);grazing=float(render((1.8973666,.1,0),mode=3)[0,0,0])
assert grazing>above+.2,'Fresnel grazing reflection/opacity is missing'
lod=[float(render((0,float(d),0),mode=1)[0,0,0]) for d in np.arange(0,30.01,.1)]
assert max(abs(a-b) for a,b in zip(lod,lod[1:]))<.008,'Distance transition pops'
print(json.dumps(dict(gpu=ctx.info['GL_RENDERER'],distance_m=distances,normal_variance=waves,mean_alpha=alpha,
                     above_alpha=above,grazing_alpha=grazing,ordinary_material_unchanged=True,smooth_transition=True),indent=2))
