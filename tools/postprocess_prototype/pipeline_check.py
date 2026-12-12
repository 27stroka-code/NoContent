from pathlib import Path
import json,time
import numpy as np,moderngl
root=Path(__file__).parent;ctx=moderngl.create_standalone_context(require=410)
vs="#version 410\nout vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0.,1.);}"
bloom=(root/'bloom.glsl').read_text();grade=(root/'grade.glsl').read_text()
def program(body,common=''):
 f='#version 410\nin vec2 uv;out vec4 result;uniform sampler2D src;uniform sampler2D glow;uniform vec2 axis;uniform float strength;\n'+common+'\nvoid main(){'+body+'}'
 p=ctx.program(vertex_shader=vs,fragment_shader=f)
 if 'src' in p:p['src'].value=0
 if 'glow' in p:p['glow'].value=1
 return p,ctx.vertex_array(p,[])
extract=program('result=vec4(nc_bright(texture(src,uv).rgb,1.0,.5),1.0);',bloom)
blur=program('result=vec4(nc_blur(src,uv,axis),1.0);',bloom)
composite=program('vec4 s=texture(src,uv);result=vec4(nc_grade(s.rgb+texture(glow,uv).rgb*strength,1.0,1.0,.2),s.a);',grade)
w,h=1280,720
pixels=np.full((h,w,4),.18,dtype='f4');pixels[:,:,3]=1;pixels[350:370,630:650,:3]=8
src=ctx.texture((w,h),4,pixels.tobytes(),dtype='f4');a=ctx.texture((w//2,h//2),4,dtype='f2');b=ctx.texture((w//2,h//2),4,dtype='f2');output=ctx.texture((w,h),4,dtype='f4')
for t in (src,a,b):t.filter=(moderngl.LINEAR,moderngl.LINEAR);t.repeat_x=False;t.repeat_y=False
fa,fb,fo=map(lambda t:ctx.framebuffer([t]),(a,b,output))
def draw(pair,target,size,source):
 target.use();ctx.viewport=(0,0,*size);source.use(0);pair[1].render(vertices=3)
def frame(enabled):
 if enabled:
  draw(extract,fa,(w//2,h//2),src)
  blur[0]['axis'].value=(2/w,0);draw(blur,fb,(w//2,h//2),a)
  blur[0]['axis'].value=(0,2/h);draw(blur,fa,(w//2,h//2),b)
 a.use(1);composite[0]['strength'].value=.16 if enabled else 0
 draw(composite,fo,(w,h),src)
for x in (False,True):
 for _ in range(5):frame(x)
 ctx.finish()
 frame(x);ctx.finish()
 image=np.frombuffer(fo.read(components=4,dtype='f4'),dtype='f4').reshape(h,w,4)
 assert np.isfinite(image).all()
 if not x:baseline=image.copy()
 else:
  assert image[360,625,0]>baseline[360,625,0], 'Bloom does not spread around bright source'
  assert np.allclose(image[0,0],baseline[0,0],atol=1e-5), 'Far background changed'
results={}
for enabled in (False,True):
 samples=[]
 for _ in range(25):
  with ctx.query(time=True) as q:frame(enabled)
  samples.append(q.elapsed/1e6)
 results['on' if enabled else 'off']={'gpu_ms_mean':float(np.mean(samples)),'gpu_ms_median':float(np.median(samples))}
results['scope']='OpenGL synthetic 1280x720 offscreen postprocessing passes only; not whole-game FPS or Vulkan.'
results['renderer']=ctx.info.get('GL_RENDERER','unknown')
(root/'benchmark-gl.json').write_text(json.dumps(results,indent=2)+'\n')
print(json.dumps(results,indent=2))
