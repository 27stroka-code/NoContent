from pathlib import Path
import numpy as np, moderngl
from build_world_gi import sdat
root=Path(__file__).resolve().parents[1]
j=sdat((root/'assets/shaders/hdr_chromatic_glsl410.sdat').read_bytes())
ctx=moderngl.create_standalone_context(require=410)
program=ctx.program(vertex_shader=j['stages'][0]['source'],fragment_shader=j['stages'][1]['source']);program['u_source_u_source_smp'].value=0;program['u_hdr'].value=(1,0,0,0)
values=[0,.0001,.0005,.001,.002,.005,.01,.02,.04,.08,.18,1,4]
actual=[]
for v in values:
 pixels=np.full((4,4,4),v,dtype='f4');pixels[:,:,3]=1
 texture=ctx.texture((4,4),4,pixels.tobytes(),dtype='f4');texture.filter=(moderngl.NEAREST,moderngl.NEAREST);texture.repeat_x=False;texture.repeat_y=False;texture.use(0)
 target=ctx.texture((4,4),4,dtype='f4');fb=ctx.framebuffer([target]);fb.use();ctx.viewport=(0,0,4,4);ctx.vertex_array(program,[]).render(vertices=3)
 color=np.frombuffer(fb.read(components=4,dtype='f4'),dtype='f4').reshape(-1,4)[0]
 assert np.isfinite(color).all() and np.allclose(color[:3],color[0],atol=1e-6),(v,color)
 actual.append(float(color[0]));fb.release();target.release();texture.release()
assert actual[0]==0 and all(a>0 for a in actual[1:]),actual
assert all(a<b for a,b in zip(actual,actual[1:])),actual
print('GL GPU chromatic HDR: neutral shadows remain visible and strictly increasing; highlight retained: PASS')
