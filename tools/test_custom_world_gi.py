"""Check the real GL4.1 GI sampler and custom-world shader resource contracts."""
from pathlib import Path
import numpy as np
import moderngl
from build_world_gi import sdat

root=Path(__file__).resolve().parents[1]
paths=[p for p in (root/'assets/shaders').glob('mesh_*.sdat') if 'Puc' in p.name and 'Nor' in p.name]
for path in paths:
    data=sdat(path.read_bytes());stage=data['stages'][1]
    assert any(b['name']=='u_fs_worldGI' and b['sizeBytes']==272 for b in stage['uniformBlocks']),path.name
    assert any(t['name']=='u_worldGI' for t in stage['textures']),path.name
    assert max(b['slot'] for s in data['stages'] for b in s['uniformBlocks'])<16,path.name

ctx=moderngl.create_standalone_context(require=410)
sample=(root/'assets/shaders/world-gi/sample.glsl').read_text()
program=ctx.program(vertex_shader='''#version 410
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0,1);}''',
fragment_shader='''#version 410
uniform vec4 field[17];uniform sampler2D atlas;uniform vec3 point;
#define GI_PARAMS field
#define GI_ATLAS atlas
#define GI_FILTERED atlas
out vec4 color;
'''+sample+'\nvoid main(){color=vec4(ncWorldIrradiance(point,vec3(0,1,0)),1);}')
pixels=np.zeros((8,80,4),dtype='f4')
for z in range(2):
    for y in range(2):
        for x in range(2):
            i=x+2*(y+2*z);pixels[i,0,0]=1;pixels[i,9:73,:2]=[100,10000];pixels[i,73]=[x,y,z,1]
atlas=ctx.texture((80,8),4,pixels.tobytes(),dtype='f4');atlas.filter=(moderngl.NEAREST,moderngl.NEAREST);atlas.use(0)
field=np.zeros((17,4),dtype='f4');field[0,3]=1;field[1]=[1,1,1,8];field[2,:3]=2
program['field'].write(field[:program['field'].array_length].tobytes());program['atlas']=0
target=ctx.texture((1,1),4,dtype='f4');framebuffer=ctx.framebuffer([target]);framebuffer.use();vao=ctx.vertex_array(program,[])
def query(point):
    program['point'].value=point;vao.render(vertices=3)
    return np.frombuffer(framebuffer.read(components=4,dtype='f4'),dtype='f4')[:3]
assert query((.3,.3,.3))[0]>.1,'GI inside declared volume missing'
for point in [(25,.3,.3),(.3,-10,.3),(.3,.3,30)]:
    assert np.max(np.abs(query(point)))<1e-7,'GI clamps/extrapolates beyond volume'
field[0,3]=0;program['field'].write(field[:program['field'].array_length].tobytes())
assert np.max(np.abs(query((.3,.3,.3))))<1e-7,'Disabled GI still illuminates'
print(f'PASS {len(paths)} custom-world shader contracts and actual GPU volume bounds')
