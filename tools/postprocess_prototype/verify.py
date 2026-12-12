from pathlib import Path
import subprocess,tempfile
import numpy as np,moderngl
root=Path(__file__).parent
bloom=(root/'bloom.glsl').read_text();grade=(root/'grade.glsl').read_text()
ctx=moderngl.create_standalone_context(require=410)
vs="#version 410\nout vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0.,1.);}"
fs="#version 410\nuniform sampler2D tex;in vec2 uv;out vec4 outputColor;\n"+bloom+grade+"\nvoid main(){vec3 b=nc_blur(tex,uv,vec2(1.0/64.0,0.0));outputColor=vec4(nc_grade(nc_bright(b,1.0,.5),1.0,1.0,.2),1.0);}"
values=np.zeros((1,64,4),dtype='f4');values[:,:,3]=1;values[0,32,:3]=8
tex=ctx.texture((64,1),4,values.tobytes(),dtype='f4');tex.filter=(moderngl.LINEAR,moderngl.LINEAR);tex.repeat_x=False;tex.use(0)
out=ctx.texture((64,1),4,dtype='f4');fb=ctx.framebuffer([out]);fb.use();ctx.viewport=(0,0,64,1)
prog=ctx.program(vertex_shader=vs,fragment_shader=fs);prog['tex'].value=0;ctx.vertex_array(prog,[]).render(vertices=3)
a=np.frombuffer(fb.read(components=4,dtype='f4'),dtype='f4').reshape(64,4)
assert np.isfinite(a).all() and a[32,0]>0 and np.max(a[0,:3])<1e-6 and np.allclose(a[:,:3],a[:,0,None],atol=1e-6)
sdk=Path(r'C:\VulkanSDK\1.4.357.0\Bin')
with tempfile.TemporaryDirectory() as td:
 path=Path(td)/'shader.frag';spv=Path(td)/'shader.spv'
 path.write_text('#version 450\nlayout(set=0,binding=0) uniform sampler2D tex;layout(location=0) in vec2 uv;layout(location=0) out vec4 outputColor;\n'+bloom+grade+'\nvoid main(){vec3 b=nc_blur(tex,uv,vec2(1.0/64.0,0.0));outputColor=vec4(nc_grade(nc_bright(b,1.0,.5),1.0,1.0,.2),1.0);}')
 subprocess.run([str(sdk/'glslangValidator.exe'),'-V','--target-env','vulkan1.0',str(path),'-o',str(spv)],check=True,capture_output=True)
 subprocess.run([str(sdk/'spirv-val.exe'),'--target-env','vulkan1.0',str(spv)],check=True,capture_output=True)
print('PASS: OpenGL GPU synthetic bloom/grade; Vulkan SPIR-V compilation and validation')
