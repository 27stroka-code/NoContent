"""Optional GPU shader regression: numpy/moderngl; no saves or game files modified."""
from pathlib import Path
import json
import moderngl
import numpy as np

ctx=moderngl.create_standalone_context(require=410)
root=Path(__file__).resolve().parents[1]
vertex='''#version 410
out vec2 v_texcoord;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);v_texcoord=p;gl_Position=vec4(p*2.-1.,0,1);}'''
prefix='''#version 410
in vec2 v_texcoord;layout(location=0) out vec4 frag_color;
uniform vec4 params[22];
#define PARAMS params
uniform sampler2D currentTex, depthTex, volumeTex, casterTex, reachTex;
uniform sampler2DShadow shadowTex;
#define CURRENT currentTex
#define DEPTH depthTex
#define VOLUME volumeTex
#define SHADOW shadowTex
#define CASTER_SIZE casterTex
#define LIGHT_REACH reachTex
'''
program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+(root/'assets/shaders/atmosphere/sun_shafts.glsl').read_text())
vao=ctx.vertex_array(program,[])
size=64
color=ctx.texture((size,size),4,np.full((size,size,4),128,dtype='u1').tobytes())
depth=ctx.texture((size,size),1,dtype='f4')
shadow=ctx.depth_texture((size,size));shadow.compare_func='<=';shadow.repeat_x=shadow.repeat_y=False
volume=ctx.texture((size,size),4);fbo=ctx.framebuffer([volume])
caster=ctx.texture((size,size),1,bytes(size*size));caster.use(4)
for name,slot in [('currentTex',0),('depthTex',1),('shadowTex',2),('volumeTex',3),('casterTex',4)]:program[name].value=slot
# Match the engine's top-left framebuffer UV and GL clip depth contracts.
inverse=np.eye(4,dtype='f4');inverse[0,0]=inverse[1,1]=5;inverse[2,2]=5;inverse[2,3]=5
light=np.diag([.2,.2,.1,1]).astype('f4')
params=np.zeros(88,dtype='f4');params[:16]=inverse.T.ravel();params[16:32]=light.T.ravel()
params[32:36]=[0,0,0,64];params[36:40]=[0,0,1,.012];params[40:44]=[1,.89,.72,4]
params[44:48]=[0,0,1,1];params[48:52]=[size,size,.05,256];params[52:56]=[0,64,1,0]
def render(blocked=False,z=1):
    depth.write(np.full((size,size),z,dtype='f4').tobytes())
    shadow.write(np.full((size,size),0 if blocked else 1,dtype='f4').tobytes())
    color.use(0);depth.use(1);shadow.use(2);color.use(3)
    program['params'].write(params.tobytes());fbo.use();vao.render(vertices=3)
    rgba=np.frombuffer(fbo.read(components=4),dtype='u1').reshape(size,size,4)
    return (rgba[:,:,:1].astype(float)/255)**2*np.array([1,.89,.72])[None,None,:]
lit=render();blocked=render(True);near=render(False,.1)
assert lit.mean()>.01,'No solar scattering'
assert blocked.max()<.0001,'Solid occluder leaks sunlight'
assert near[24:40,24:40].mean()<lit[24:40,24:40].mean()*.3,'Scattering continues behind scene depth'
print(json.dumps(dict(gpu=ctx.info['GL_RENDERER'],lit_energy=float(lit.mean()),blocked_energy=float(blocked.mean()),foreground_energy=float(near[24:40,24:40].mean())),indent=2))

# Compare against the previous balance on the GPU: warmth affects only sunlit
# surfaces, keeps brightness stable, and leaves the cool shadow fill unchanged.
shader_source=(root/'assets/shaders/atmosphere/sun_shafts.glsl').read_text()
baseline_source=shader_source.replace('warmSunlight(baseColor*1.08+vec3(.045)*lift)',
                                      '(baseColor*1.08+vec3(.045)*lift)')
assert baseline_source!=shader_source,'Warmth comparison no longer bypasses the adjustment'
baseline_program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+baseline_source)
baseline_vao=ctx.vertex_array(baseline_program,[])
for name,slot in [('currentTex',0),('depthTex',1),('shadowTex',2),('volumeTex',3),('casterTex',4)]:baseline_program[name].value=slot
out=ctx.texture((size,size),4);composite=ctx.framebuffer([out])
volume.write(bytes(size*size*4));params[52]=1;params[38]=-1;params[55]=0
depth.write(np.full((size,size),.9,dtype='f4').tobytes())
for grey in [32,128]:
    color.write(np.full((size,size,4),grey,dtype='u1').tobytes())
    colors=[];baseline_colors=[]
    for blocked_flag in [False,True]:
        shadow.write(np.full((size,size),0 if blocked_flag else 1,dtype='f4').tobytes())
        color.use(0);depth.use(1);shadow.use(2);volume.use(3);program['params'].write(params.tobytes())
        composite.use();vao.render(vertices=3)
        pixels=np.frombuffer(composite.read(components=4),dtype='u1').reshape(size,size,4)
        rgb=pixels[16:48,16:48,:3].mean(axis=(0,1));colors.append(rgb)
        baseline_program['params'].write(params.tobytes());baseline_vao.render(vertices=3)
        pixels=np.frombuffer(composite.read(components=4),dtype='u1').reshape(size,size,4)
        baseline_colors.append(pixels[16:48,16:48,:3].mean(axis=(0,1)))
    luminance=lambda rgb: np.dot((rgb/255.)**2.2,[.2126,.7152,.0722])
    brightness_ratio=luminance(colors[0])/luminance(baseline_colors[0])
    print(json.dumps(dict(material_grey=grey,sun_rgb=colors[0].tolist(),previous_sun_rgb=baseline_colors[0].tolist(),sun_brightness_ratio=brightness_ratio,shade_rgb=colors[1].tolist())))
    assert 3<=colors[0][0]-colors[0][2]<30,'Sun warmth must be visible but restrained'
    assert abs(brightness_ratio-1)<.02,'Sun warmth changed perceived brightness'
    assert np.array_equal(colors[1],baseline_colors[1]),'Sun warmth changed shadow colours'
    assert 3<colors[1][2]-colors[1][0]<20,'Shadow should be grey with a mild cool tint, not a blue surface'
    assert (colors[1].max()-colors[1].min())/colors[1].max()<.20,'Neutral material is too saturated in shade'

# Compare a vertical wall and an upward floor with identical albedo and shadow.
# The distinction must follow world orientation, not screen position/brightness.
color.write(np.full((size,size,4),32,dtype='u1').tobytes());shadow.write(np.zeros((size,size),dtype='f4').tobytes())
def composite_rgb():
    color.use(0);depth.use(1);shadow.use(2);volume.use(3);program['params'].write(params.tobytes())
    composite.use();vao.render(vertices=3)
    pixels=np.frombuffer(composite.read(components=4),dtype='u1').reshape(size,size,4)
    return pixels[16:48,16:48,:3].mean(axis=(0,1))
wall_rgb=composite_rgb()
floor_inverse=np.array([[5,0,0,0],[0,0,-5,4],[0,5,0,0],[0,0,0,1]],dtype='f4')
params[:16]=floor_inverse.T.ravel();params[32:35]=[0,2,0];params[36:39]=[0,1,0]
floor_rgb=composite_rgb()
assert np.dot(floor_rgb-wall_rgb,[.2126,.7152,.0722])>12,'Shadowed floor is not lighter than wall'
assert 3<floor_rgb[2]-floor_rgb[0]<20,'Floor must balance grey and cool skylight'
print(json.dumps(dict(shadow_wall_rgb=wall_rgb.tolist(),shadow_floor_rgb=floor_rgb.tolist())))

# World-space caster metadata changes only the shadow illumination tint.
params[55]=1;params[54]=1
caster.write(bytes(size*size));large_shadow=composite_rgb()
caster.write(bytes([255])*(size*size));small_shadow=composite_rgb()
caster.write(bytes([128])*(size*size));medium_shadow=composite_rgb()
assert np.array_equal(large_shadow,floor_rgb),'Large caster shadow changed'
assert np.ptp(small_shadow)<=1,'Small neutral material shadow retains a blue cast'
assert 0<medium_shadow[2]-medium_shadow[0]<large_shadow[2]-large_shadow[0],'Neutrality transition is not smooth'
luma=lambda rgb: np.dot((rgb/255.)**2.2,[.2126,.7152,.0722])
# Linear illumination energy is preserved; the existing nonlinear vibrance /
# RGBA8 quantisation can shift the displayed luminance by a few percent.
assert abs(luma(small_shadow)/luma(large_shadow)-1)<.05,'Neutrality changed shadow brightness excessively'
# Full sunlight occlusion plus weak reflected fill. Caster size may change tint,
# but a small caster must get the same dim ambient as a large caster.
params[72]=1;params[74]=.18;params[75]=.4
caster.write(bytes(size*size));dim_large=composite_rgb()
caster.write(bytes([255])*(size*size));dim_small=composite_rgb()
assert luma(dim_large)<luma(large_shadow)*.5,'Shadow fixture did not attenuate ambient light'
assert abs(luma(dim_small)/luma(dim_large)-1)<.08,'Small caster escaped ambient attenuation'
params[72:76]=0
caster.write(bytes([128])*(size*size))
params[54]=0;assert np.array_equal(composite_rgb(),floor_rgb),'Strength zero does not restore the original style'
params[54]=1;caster.write(bytes([255])*(size*size))
green=np.full((size,size,4),255,dtype='u1');green[:,:,:3]=[40,128,60];color.write(green.tobytes())
green_shadow=composite_rgb();assert green_shadow[1]>max(green_shadow[0],green_shadow[2])+30,'Neutrality desaturates the receiver material'
color.write(np.full((size,size,4),32,dtype='u1').tobytes());params[55]=0
print(json.dumps(dict(large_shadow=large_shadow.tolist(),medium_shadow=medium_shadow.tolist(),small_shadow=small_shadow.tolist(),green_receiver=green_shadow.tolist())))

# The display grade is separate from the atmospheric lighting. A neutral
# input remains neutral, and the Pine white shoulder intentionally maps
# scene-linear 1.0 below display white without an LDR white renormalisation.
grade_source=(root/'assets/shaders/atmosphere/pine_grade.glsl').read_text(encoding='utf-8')
grade_program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+'#define SOURCE CURRENT\n'+grade_source)
grade_vao=ctx.vertex_array(grade_program,[]);grade_program['currentTex'].value=0
ramp=np.linspace(0,255,size).round().astype('u1');ramp_rgba=np.repeat(ramp[None,:,None],size,axis=0);ramp_rgba=np.repeat(ramp_rgba,4,axis=2)
color.write(ramp_rgba.tobytes());color.use(0);composite.use();grade_vao.render(vertices=3)
ramp_rgb=np.frombuffer(composite.read(components=4),dtype='u1').reshape(size,size,4)[size//2,:,:3].astype(int)
assert np.max(np.ptp(ramp_rgb,axis=1))==0,'Colour grade dyes a neutral ramp'
assert np.all(np.diff(ramp_rgb[:,0])>=0),'Tone curve reverses grey brightness'
pine_white=.95/(1+.95**2)**.5
white_level=int(round(255*pine_white**((1.10+.20*pine_white**.5)/2.2)))
assert np.all(ramp_rgb[0]==0) and np.all(ramp_rgb[-1]==white_level),'Pine black or white shoulder changed' 
chips=[]
for chip in ([180,50,35],[40,160,55],[40,65,175]):
    rgba=np.empty((size,size,4),dtype='u1');rgba[:,:,:3]=chip;rgba[:,:,3]=255;color.write(rgba.tobytes())
    composite.use();grade_vao.render(vertices=3)
    rgb=np.frombuffer(composite.read(components=4),dtype='u1').reshape(size,size,4)[size//2,size//2,:3]
    assert np.argmax(rgb)==np.argmax(chip),'Vibrance changed the dominant material colour'
    assert 0<rgb.min() and rgb.max()<255,'Vibrance clips this material colour'
    chips.append(rgb.tolist())
print(json.dumps(dict(neutral_ramp_channel_spread=int(np.max(np.ptp(ramp_rgb,axis=1))),graded_rgb_chips=chips)))

# Ray-cast depth fixture: a floor meeting a wall, viewed in perspective. Compare
# real shading against the same shader with only the contact term bypassed.
# No game save, scene geometry or installed shader is changed by this test.
eye=np.array([0,2,4],dtype='f4');target=np.array([0,.3,-2],dtype='f4')
forward=(target-eye);forward/=np.linalg.norm(forward)
right=np.cross(forward,[0,1,0]);right/=np.linalg.norm(right);up=np.cross(right,forward)
view=np.eye(4,dtype='f4');view[:3,:3]=np.array([right,up,-forward]);view[:3,3]=-view[:3,:3]@eye
projection=np.zeros((4,4),dtype='f4');projection[0,0]=projection[1,1]=1.5
projection[2,2]=-(100+.05)/(100-.05);projection[2,3]=-2*100*.05/(100-.05);projection[3,2]=-1
vp=projection@view;inverse=np.linalg.inv(vp)
yy,xx=np.mgrid[:size,:size];uv=np.stack([(xx+.5)/size,(yy+.5)/size],axis=-1)
clip=np.concatenate([uv[...,:1]*2-1,1-uv[...,1:]*2,np.ones((size,size,2))],axis=-1)
far=clip@inverse.T;far=far[...,:3]/far[...,3:];rays=far-eye
floor_t=-eye[1]/rays[...,1];wall_t=(-2-eye[2])/rays[...,2]
floor_t=np.where(floor_t>0,floor_t,np.inf);wall_t=np.where(wall_t>0,wall_t,np.inf)
points=eye+rays*np.minimum(floor_t,wall_t)[...,None]
clip=np.concatenate([points,np.ones((size,size,1))],axis=-1)@vp.T
fixture_depth=(clip[...,2]/clip[...,3]*.5+.5).astype('f4')
depth.write(fixture_depth.tobytes());color.write(np.full((size,size,4),128,dtype='u1').tobytes())
params[:16]=inverse.T.ravel();params[32:35]=eye
source=(root/'assets/shaders/atmosphere/sun_shafts.glsl').read_text()
baseline_source=source.replace('float contact=cornerOcclusion(uv,world,normal);','float contact=0.;')
assert baseline_source!=source,'Contact test must bypass the current contact term'
baseline=ctx.program(vertex_shader=vertex,fragment_shader=prefix+baseline_source)
baseline_vao=ctx.vertex_array(baseline,[])
for name,slot in [('currentTex',0),('depthTex',1),('shadowTex',2),('volumeTex',3)]:baseline[name].value=slot
near_crease=(points[...,1]<.5)&(points[...,2]<-1.5)
flat=(points[...,1]<.01)&(points[...,2]>0)&(points[...,2]<2)
def contact_pixels(shader,array,sun):
    params[36:39]=sun;shader['params'].write(params.tobytes())
    color.use(0);depth.use(1);shadow.use(2);volume.use(3);composite.use();array.render(vertices=3)
    return np.frombuffer(composite.read(components=4),dtype='u1').reshape(size,size,4)[...,:3].astype(float)
differences=[]
for sun in ([1,0,0],[0,0,1]):
    shaded=contact_pixels(program,vao,sun);unshaded=contact_pixels(baseline,baseline_vao,sun)
    darkening=(unshaded-shaded).mean(axis=2);mean=float(darkening[near_crease].mean());differences.append(mean)
    assert mean>.5,'Visible concave crease has no contact shading'
    assert abs(darkening[flat]).max()<=1,'Flat floor received false contact shading'
    assert np.min(shaded/np.maximum(unshaded,1))>.80,'Contact shading is too strong'
assert differences[0]>differences[1]*1.1,'Sun-parallel crease is not preferred'
print(json.dumps(dict(contact_parallel_rgb8=differences[0],contact_crosswise_rgb8=differences[1],flat_darkening_max=float(abs(darkening[flat]).max()))))

# A one-pixel foreground blade must not tilt the neighbouring receiver plane.
normal_source=source[:source.index('float sceneDistance')] + source[
    source.index('vec3 surfaceTangent'):source.index('float surfaceSunlight')]
normal_source+='''
void main(){
    float d=texture(DEPTH,v_texcoord).r;
    vec3 n=surfaceNormal(v_texcoord,d,worldAt(v_texcoord,d));
    frag_color=vec4(n*.5+.5,1.);
}'''
normal_program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+normal_source)
normal_vao=ctx.vertex_array(normal_program,[])
params[:16]=np.eye(4,dtype='f4').ravel()
params[32:35]=[0,0,5]
normal_program['params'].write(params.tobytes())
normal_program['depthTex'].value=1
with_blade=np.full((size,size),.8,dtype='f4')
with_blade[:,size//2]=.6
depth.write(with_blade.tobytes());depth.use(1);composite.use();normal_vao.render(vertices=3)
normals=np.frombuffer(composite.read(components=4),dtype='u1').reshape(size,size,4)
for column in (size//2-1,size//2+1):
    assert np.min(normals[:,column,2])>=254,'Foreground edge tilted the adjacent receiver'
print('PASS: receiver normals stay flat on both sides of a one-pixel blade')


# Test actual PCF classification with the same depth and different object IDs.
start=source.index('float surfaceSunlight(')
end=source.index('float cornerOcclusion(',start)
ids='''
uniform sampler2D lightIds, receiverIds;
#define LIGHT_IDS lightIds
#define RECEIVER_IDS receiverIds
'''
classification=ctx.program(vertex_shader=vertex,fragment_shader=prefix+ids+source[start:end]+'''
void main(){
    float selfShadow;
    float visibility=surfaceSunlight(v_texcoord,vec3(0),vec3(0,1,0),selfShadow);
    frag_color=vec4(selfShadow,visibility,0,1);
}''')
id_vao=ctx.vertex_array(classification,[])
caster_ids=ctx.texture((1,1),4,bytes([7,0,0,255]))
receiver_ids=ctx.texture((1,1),4)
caster_ids.use(6);receiver_ids.use(7);shadow.use(2)
classification['lightIds'].value=6
classification['receiverIds'].value=7
classification['shadowTex'].value=2
params[16:32]=np.eye(4,dtype='f4').ravel()
params[56:72]=np.eye(4,dtype='f4').ravel()
params[36:39]=[0,1,0]
params[44:48]=[0,0,1,1]
params[55]=2
classification['params'].write(params.tobytes())
def sample_caster(receiver,depth_value):
    receiver_ids.write(bytes([receiver,0,0,255]))
    shadow.write(np.full((size,size),depth_value,dtype='f4').tobytes())
    composite.use()
    id_vao.render(vertices=3)
    return composite.read(components=4)[(size//2*size+size//2)*4]
assert sample_caster(7,0)==255,'Matching objects must detect self-shadow'
assert sample_caster(8,0)==0,'External occlusion must keep its original shade'
assert sample_caster(0,0)==0,'Background must never match a caster'
assert sample_caster(7,1)==0,'Sunlit pixels must not receive self-shadow fill'
print('PASS: only a matching, occluded receiver gets self-shadow fill')
