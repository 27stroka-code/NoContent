"""GPU regression for the actual GI and sun-fill volume samplers.

A 100m room has walls exactly on their boundaries. Subpixel interpolation and
depth reconstruction must not turn those walls into a checkerboard. Requires
numpy/moderngl, and never changes a game save or installed shader.
"""
from pathlib import Path
import json
import moderngl
import numpy as np

root=Path(__file__).resolve().parents[1]
ctx=moderngl.create_standalone_context(require=410)
vertex='''#version 410
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0,1);}'''
prefix='''#version 410
in vec2 uv;layout(location=0) out vec4 result;
uniform vec3 point,axis;uniform float span;
'''
output=ctx.texture((256,4),4,dtype='f4');fbo=ctx.framebuffer([output])

def sample(program,point,axis,span):
    program['point'].value=tuple(point);program['axis'].value=tuple(axis);program['span'].value=span
    fbo.use();ctx.vertex_array(program,[]).render(vertices=3)
    return np.frombuffer(fbo.read(components=4,dtype='f4'),dtype='f4').reshape(4,256,4)[...,:3]

gi_source=(root/'assets/shaders/world-gi/sample.glsl').read_text()
gi=ctx.program(vertex_shader=vertex,fragment_shader=prefix+'''
uniform vec4 field[17];uniform sampler2D atlas;
#define GI_PARAMS field
#define GI_ATLAS atlas
#define GI_FILTERED atlas
'''+gi_source+'''
void main(){result=vec4(ncWorldIrradiance(point+axis*((uv.x*2.-1.)*span),-axis),1);}
''')
params=np.zeros((17,4),dtype='f4');params[0]=[-49.88,.12,-49.88,1];params[1]=[99.76,31.76,99.76,8];params[2]=[2,2,2,0]
atlas=np.zeros((8,80,4),dtype='f4')
for z in range(2):
    for y in range(2):
        for x in range(2):
            i=x+2*(y+2*z);atlas[i,0,:3]=1/.282094792
            atlas[i,9:73,:2]=[10000,100000000]
            atlas[i,73]=[* (params[0,:3]+params[1,:3]*[x,y,z]),1]
texture=ctx.texture((80,8),4,atlas.tobytes(),dtype='f4');texture.use(0)
gi['atlas'].value=0;gi['field'].write(params.tobytes())
gi_spread=[]
for dimension in range(3):
    for side in [-1,1]:
        point=np.array([0,16,0.],dtype='f4');point[dimension]=([50,32,50][dimension] if side==1 else [-50,0,-50][dimension])
        axis=np.zeros(3);axis[dimension]=side
        values=sample(gi,point,axis,.0001)
        spread=float(np.ptp(values));gi_spread.append(spread)
        assert values.min()>.999 and spread<.00001,'GI has a discontinuity on a volume face'
        halfway=sample(gi,point+axis*.06,axis,0).mean()
        assert .49<halfway<.51,'GI guard band is not a smooth transition'
        assert sample(gi,point+axis*.15,axis,0).max()==0,'GI escapes its guard band'

# Compile the real atmosphere code but select only its world-volume fill path.
sun_source=(root/'assets/shaders/atmosphere/sun_shafts.glsl').read_text().replace('void main(){','void unusedAtmosphereMain(){')
sun=ctx.program(vertex_shader=vertex,fragment_shader=prefix+'''
uniform vec4 params[22];
#define PARAMS params
uniform sampler2D currentTex,depthTex,volumeTex,casterTex,reachTex;
uniform sampler2DShadow shadowTex;
#define CURRENT currentTex
#define DEPTH depthTex
#define VOLUME volumeTex
#define CASTER_SIZE casterTex
#define LIGHT_REACH reachTex
#define SHADOW shadowTex
#define v_texcoord uv
#define frag_color result
'''+sun_source+'''
void main(){result=vec4(vec3(smoothSunFill(point+axis*((uv.x*2.-1.)*span))),1);}
''')
params=np.zeros((22,4),dtype='f4');params[13,3]=1;params[18,0]=1
params[19,:3]=[-50,-16,-50];params[20,:3]=[50,32,50];params[21,:3]=[3,3,3]
sun['params'].write(params.tobytes());reach=ctx.texture((9,3),1,np.full((3,9),.2,dtype='f4').tobytes(),dtype='f4');reach.use(0);sun['reachTex'].value=0
sun_spread=[]
for dimension in range(3):
    for side in [-1,1]:
        point=np.array([0,16,0.],dtype='f4');point[dimension]=([50,48,50][dimension] if side==1 else [-50,-16,-50][dimension])
        axis=np.zeros(3);axis[dimension]=side
        values=sample(sun,point,axis,.005)
        spread=float(np.ptp(values));sun_spread.append(spread)
        assert values.max()<.2001 and spread<.00001,'Sun fill switches to fallback on the exact wall plane'
        half=sample(sun,point+axis*params[20,dimension]*.5,axis,0).mean()
        assert .599<half<.601,'Sun fill must fade to fallback over one outer cell'
        assert sample(sun,point+axis*params[20,dimension]*1.1,axis,0).min()==1,'Sun fill extrapolates beyond the fallback'
print(json.dumps(dict(gpu=ctx.info['GL_RENDERER'],gi_face_spread_max=max(gi_spread),sun_face_spread_max=max(sun_spread),faces_checked=12,guard_fades='PASS'),indent=2))
