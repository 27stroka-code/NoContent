"""GPU regression for subpixel far edges; optional numpy + moderngl, no game data."""
from pathlib import Path
import json
import moderngl
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
ctx = moderngl.create_standalone_context(require=410)
W = H = 128
vertex = '''#version 410
out vec2 v_texcoord;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
v_texcoord=p;gl_Position=vec4(p*2.-1.,0,1);}'''
prefix = '''#version 410
in vec2 v_texcoord;
layout(location=0) out vec4 frag_color;
layout(location=1) out vec4 outDepth;
uniform vec4 u_taa[10];
#define PARAMS u_taa
uniform sampler2D CURRENT, DEPTH, HISTORY, HISTORY_DEPTH;
'''

def halton(i, base):
    r, f = 0., 1.
    while i:
        f /= base
        r += f * (i % base)
        i //= base
    return r - .5

def depth(metres):
    n, f = .05, 500.
    return f / (f-n) - f*n / ((f-n)*metres)

def run(source, mode='edge', *, de_jitter=False):
    program = ctx.program(vertex_shader=vertex, fragment_shader=prefix+source)
    vao = ctx.vertex_array(program, [])
    colour = ctx.texture((W,H),4,dtype='f1')
    z = ctx.texture((W,H),1,dtype='f4')
    targets = [[ctx.texture((W,H),4,dtype='f1') for _ in range(2)] for _ in range(2)]
    fbos = [ctx.framebuffer(t) for t in targets]
    for i,name in enumerate(['CURRENT','DEPTH','HISTORY','HISTORY_DEPTH']):
        program[name].value = i
    yy, xx = np.mgrid[:H,:W] + .5
    outputs, inputs = [], []
    previous = np.eye(4,dtype='f4')
    for frame in range(96):
        jx, jy = halton(frame%8+1,2), halton(frame%8+1,3)
        matrix = np.eye(4,dtype='f4')
        matrix[0,3],matrix[1,3] = 2*jx/W,-2*jy/H
        if mode in ('edge','sky'):
            # Subpixel diagonal rails at 40m, background at 80m.
            mask = np.mod(xx-jx + .41*(yy-jy),11.) < .7
            values = np.where(mask,.9,.08)
            depths = np.where(mask,depth(40),1. if mode=='sky' else depth(80))
        elif mode=='flash':
            values = np.full((H,W),.1 if frame<48 else .9)
            depths = np.full((H,W),depth(40))
        else:
            # Foreground vanishes: old foreground must never bleed into background.
            mask = (xx<64) & (frame<48)
            values = np.where(mask,.9,.08)
            depths = np.where(mask,depth(40),depth(80))
        rgba = np.empty((H,W,4),dtype='u1')
        rgba[:,:,:3] = (values[:,:,None]*255).astype('u1');rgba[:,:,3]=255
        colour.write(rgba.tobytes());z.write(depths.astype('f4').tobytes())
        params = np.zeros(40,dtype='f4')
        params[:16] = np.linalg.inv(matrix).T.ravel()
        params[16:32] = previous.T.ravel()
        params[32:35] = W,H,frame>0
        params[36:38] = .05,500
        if de_jitter:params[38:40]=jx/W,jy/H
        program['u_taa'].write(params.tobytes())
        colour.use(0);z.use(1)
        targets[1-frame%2][0].use(2);targets[1-frame%2][1].use(3)
        fbos[frame%2].use();vao.render(vertices=3)
        output = np.frombuffer(fbos[frame%2].read(components=4),dtype='u1').reshape(H,W,4)[:,:,:3].mean(axis=2)/255.
        outputs.append(output);inputs.append(values)
        previous = np.eye(4,dtype='f4') if de_jitter else matrix
    for f in fbos:f.release()
    for t in [colour,z]+sum(targets,[]):t.release()
    vao.release();program.release()
    if mode in ('edge','sky'):
        return float(np.std(np.array(outputs)[64:],axis=0).mean()),float(np.std(np.array(inputs)[64:],axis=0).mean())
    return float(np.abs(outputs[48][8:-8,8:56]-(.9 if mode=='flash' else .08)).mean())

if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser();parser.add_argument('--baseline',type=Path,required=True)
    args=parser.parse_args()
    before=run(args.baseline.read_text())[0]
    shader=(ROOT/'assets/shaders/color/srgb.glsl').read_text()+'\n'+(ROOT/'assets/shaders/taa/resolve.glsl').read_text()
    after,raw=run(shader,de_jitter=True)
    sky_before=run(args.baseline.read_text(),'sky')[0]
    sky_after=run(shader,'sky',de_jitter=True)[0]
    flash,disocclusion=run(shader,'flash',de_jitter=True),run(shader,'disocclusion',de_jitter=True)
    result=dict(gpu=ctx.info['GL_RENDERER'],raw_temporal_deviation=raw,
                previous_taa_deviation=before,taa_deviation=after,
                sky_previous_deviation=sky_before,sky_deviation=sky_after,
                flash_first_frame_error=flash,disocclusion_first_frame_error=disocclusion)
    print(json.dumps(result,indent=2))
    assert after<before*.85, 'Far-edge shimmer did not improve by at least 15%'
    assert after<raw*.65, 'Insufficient subpixel accumulation'
    assert sky_after<sky_before*.85, 'Silhouettes against sky still shimmer'
    assert flash<.03 and disocclusion<.01, 'History leaks after flash/disocclusion'
