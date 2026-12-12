"""Run the actual sunlight-fill GLSL against controlled light-space geometry."""
from pathlib import Path
import json
import numpy as np
import moderngl

root=Path(__file__).resolve().parents[1]
ctx=moderngl.create_standalone_context(require=410)
vertex='''#version 410
out vec2 v_texcoord;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);v_texcoord=p;gl_Position=vec4(p*2.-1.,0,1);}'''
prefix='''#version 410
in vec2 v_texcoord;layout(location=0) out vec4 frag_color;
uniform vec4 params[22];
#define PARAMS params
uniform sampler2D currentTex,depthTex,volumeTex,casterTex,reachTex;
uniform sampler2DShadow shadowTex;
#define CURRENT currentTex
#define DEPTH depthTex
#define VOLUME volumeTex
#define SHADOW shadowTex
#define CASTER_SIZE casterTex
#define LIGHT_REACH reachTex
uniform vec3 testPoint;
'''
source=(root/'assets/shaders/atmosphere/sun_shafts.glsl').read_text(encoding='utf-8')
source=source.replace('void main(){','void atmosphereMain(){')
program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+source+'''
void main(){frag_color=vec4(vec3(sunFillFalloff(testPoint)),1.);}
''')
vao=ctx.vertex_array(program,[])
size=512
# A finite 4x4 m sunlit wall at X=0, facing -X. Receivers move away from
# its reflecting side. A point on its back must receive no reflected energy.
light=np.array([[0,0,1/32,0],[0,1/32,0,0],[-1/32,0,0,0],[0,0,0,1]],dtype='f4')
params=np.zeros(88,dtype='f4');params[16:32]=light.T.ravel()
params[56:72]=np.linalg.inv(light).T.ravel();params[55]=1;params[72:76]=[1,.12,.18,.45]
params[36:39]=[-1,0,0];params[79]=3.2
depth=np.full((size,size),.5,dtype='f4')
enc=np.mod(depth[...,None]*np.array([1,255]),1);enc[...,0]-=enc[...,1]/255
data=np.zeros((size,size,4),dtype='u1');data[...,1:3]=np.round(enc*255).astype('u1')
data[size//2-16:size//2+16,size//2-16:size//2+16,3]=255
geometry=ctx.texture((size,size),4,data.tobytes());geometry.use(4);program['casterTex'].value=4
out=ctx.texture((1,1),4,dtype='f4');fbo=ctx.framebuffer([out]);fbo.use()
def factor(point):
    program['testPoint'].value=point;program['params'].write(params.tobytes());vao.render(vertices=3)
    return float(np.frombuffer(fbo.read(components=4,dtype='f4'),dtype='f4')[0])
distances=[1,4,8,16,24]
values=[factor((-d,0,0)) for d in distances]
assert all(a>b for a,b in zip(values,values[1:])),values
irradiance=lambda v:-.12*np.log(max(1e-8,(1-v)/.82))
ratio=irradiance(values[2])/irradiance(values[3])
assert 3.5<ratio<4.1,('Finite reflected source does not approach inverse-square falloff',ratio)
assert abs(factor((8,0,0))-.18)<.001,'The back of a lit wall reflects through itself'
assert factor((0,8,0))<.19,'Coplanar surfaces illuminate each other without facing'
# The shadow projection bounds locate emitters, not receivers. Cache cells
# just below a floor/corner can project outside the shadow image and still
# receive the same finite reflected light. Returning full fill there creates
# a luminous wedge once the world cache interpolates those cells.
projection_boundary_jumps=[]
for axis in [1,2]:
    for side in [-1,1]:
        samples=[]
        for offset in [-.0001,.0001]:
            point=[-24.,0.,0.];point[axis]=side*(32+offset)
            samples.append(factor(tuple(point)))
        jump=abs(samples[1]-samples[0]);projection_boundary_jumps.append(jump)
        assert jump<.0001,('Receiver crossing the shadow projection switches to full ambient fill',axis,side,samples)
off_projection=factor((-24,0,40))
assert .18<off_projection<.25,'Off-projection receivers get fabricated ambient instead of finite reflected energy'
larger=data.copy();larger[size//2-32:size//2+32,size//2-32:size//2+32,3]=255
geometry.write(larger.tobytes());area_ratio=irradiance(factor((-24,0,0)))/irradiance(values[4])
assert 3.7<area_ratio<4.1,('Emitter area does not affect illumination',area_ratio)
geometry.write(data.tobytes())
before=factor((-12,0,0));params[32:35]=[100,-50,80]
params[:16]=np.diag([7,3,2,1]).astype('f4').ravel()
assert factor((-12,0,0))==before,'World light reach changed with the camera'
params[72]=0;assert factor((-12,0,0))==1,'Strength zero does not restore old fill'
params[72]=1;params[55]=0;assert factor((-12,0,0))==1,'Missing geometry has no safe fallback'
params[55]=1;geometry.write(bytes(size*size*4));assert factor((-12,0,0))==1,'Empty geometry invents occlusion'
print(json.dumps(dict(gpu=ctx.info['GL_RENDERER'],distance_m=distances,fill_ratio=values,
                     inverse_square_ratio=ratio,quadruple_area_ratio=area_ratio,
                     front_back_directionality=True,camera_invariant=True,unmapped_fallback=True,
                     projection_boundary_jump_max=max(projection_boundary_jumps),off_projection_fill=off_projection),indent=2))

# Execute the same bounded volume pass used by the game, then check smooth
# interpolation through several grid boundaries and under camera changes.
geometry.write(data.tobytes());params[76:79]=[-24,-4,-12];params[80:83]=[2,2,2];params[84:87]=[25,17,13];params[52]=2
field_program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+(root/'assets/shaders/atmosphere/sun_shafts.glsl').read_text(encoding='utf-8'))
field_vao=ctx.vertex_array(field_program,[])
dummy=ctx.texture((1,1),4,bytes(4));shadow=ctx.depth_texture((1,1));shadow.compare_func='<='
for slot in [0,1,3,5]:dummy.use(slot)
shadow.use(2);geometry.use(4)
for name,slot in [('currentTex',0),('depthTex',1),('shadowTex',2),('volumeTex',3),('casterTex',4),('reachTex',5)]:
    if name in field_program:field_program[name].value=slot
field=ctx.texture((25*13,17),4);field_fbo=ctx.framebuffer([field]);field_fbo.use()
field_program['params'].write(params.tobytes());field_vao.render(vertices=3)
sample_program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+source+'''
void main(){frag_color=vec4(vec3(smoothSunFill(testPoint)),1.);}
''')
sample_vao=ctx.vertex_array(sample_program,[]);sample_program['reachTex'].value=5;field.use(5);fbo.use()
def smooth_factor(x):
    sample_program['testPoint'].value=(x,0,0);sample_program['params'].write(params.tobytes());sample_vao.render(vertices=3)
    return float(np.frombuffer(fbo.read(components=4,dtype='f4'),dtype='f4')[0])
curve=[smooth_factor(float(x)) for x in np.linspace(-20,-4,161)]
maximum_step=max(abs(a-b) for a,b in zip(curve,curve[1:]))
assert maximum_step<.02,('Light volume has abrupt bands',maximum_step)
# The near field can change rapidly near the emitting wall. Check actual C0
# continuity at grid boundaries independently of the physical gradient there.
boundary_steps=[abs(smooth_factor(x-.0001)-smooth_factor(x+.0001)) for x in range(-20,0,2)]
assert max(boundary_steps)<.001,('Discontinuous grid boundary',boundary_steps)
assert curve[-1]>curve[0]+.3,'Volume interpolation lost distance falloff'
before=smooth_factor(-8);params[32:35]=[-80,100,70];assert smooth_factor(-8)==before
print(json.dumps(dict(volume_cells=25*17*13,max_change_per_10cm=maximum_step,
                     maximum_grid_boundary_jump=max(boundary_steps),near_fill=curve[-1],far_fill=curve[0],smooth_camera_invariant=True)))
