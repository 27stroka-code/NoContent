from pathlib import Path
import numpy as np, moderngl
ctx=moderngl.create_standalone_context(require=410)
vertex='#version 410\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0,1);}'
prefix='#version 410\nuniform vec4 params[22];\n#define PARAMS params\nuniform sampler2D casterTex;\n#define CASTER_SIZE casterTex\nuniform vec3 point;\nout vec4 color;\n'
root=Path(__file__).resolve().parents[1]
path=root/'assets/shaders/atmosphere/sun_shafts.glsl'
source=path.read_text(encoding='utf-8')
func=source[source.index('float shadowTint('):source.index('bool sunlitPoint(')]
program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+func+
                    '\nvoid main(){color=vec4(shadowTint(point),0,0,1);}')
pixels=np.zeros((2,2,4),dtype='u1')
pixels[:,:,3]=255
pixels[:,0,0]=64
pixels[:,1,0]=192
texture=ctx.texture((2,2),4,pixels.tobytes())
texture.use(0)
program['casterTex'].value=0
params=np.zeros(88,dtype='f4')
params[16:32]=np.eye(4,dtype='f4').ravel()
params[54:56]=1
program['params'].write(params.tobytes())
out=ctx.texture((1,1),4,dtype='f4')
fbo=ctx.framebuffer([out])
fbo.use()
vao=ctx.vertex_array(program,[])

def sample(x):
    program['point'].value=(x,0,0)
    vao.render(vertices=3)
    return np.frombuffer(fbo.read(components=4,dtype='f4'),dtype='f4')[0]

np.testing.assert_allclose([sample(-.5),sample(0),sample(.5)],[64/255,128/255,192/255],atol=.001)
pixels[:,1,3]=0
texture.write(pixels.tobytes())
np.testing.assert_allclose([sample(0),sample(.5)],[32/255,0],atol=.001)
print('PASS: shadow tint interpolates across valid caster samples')
