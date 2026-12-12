"""GPU coverage regression: stationary/moving thin silhouettes, HDR and clean interiors."""
from pathlib import Path
import argparse,json
import numpy as np
from test_taa_edges import ctx,vertex,prefix,halton,depth

def run(source, *, moving=False, hdr=False, flat=False, de_jitter=False):
    w=h=128
    program=ctx.program(vertex_shader=vertex,fragment_shader=prefix+source)
    vao=ctx.vertex_array(program,[])
    colour=ctx.texture((w,h),4,dtype='f4');z=ctx.texture((w,h),1,dtype='f4')
    targets=[[ctx.texture((w,h),4,dtype='f2' if hdr else 'f1') for _ in range(2)] for _ in range(2)]
    fbos=[ctx.framebuffer(t) for t in targets]
    for i,name in enumerate(['CURRENT','DEPTH','HISTORY','HISTORY_DEPTH']):program[name].value=i
    yy,xx=np.mgrid[:h,:w]+.5
    previous=np.eye(4,dtype='f4');errors=[];times=[];outputs=[];accepted=[]
    fg,bg=(6.,.05) if hdr else (.9,.08)
    for frame in range(96):
        jx,jy=halton(frame%8+1,2),halton(frame%8+1,3)
        camera=frame*.35 if moving else 0.
        matrix=np.eye(4,dtype='f4');matrix[0,3]=2*(jx-camera)/w;matrix[1,3]=-2*jy/h
        mask=np.mod(xx-jx+camera+.41*(yy-jy),11.)<.7
        values=np.full((h,w),.3) if flat else np.where(mask,fg,bg)
        depths=np.full((h,w),depth(40)) if flat else np.where(mask,depth(40),depth(80))
        rgba=np.ones((h,w,4),dtype='f4');rgba[:,:,:3]=values[:,:,None]
        colour.write(rgba.tobytes());z.write(depths.astype('f4').tobytes())
        params=np.zeros(40,dtype='f4');params[:16]=np.linalg.inv(matrix).T.ravel();params[16:32]=previous.T.ravel()
        params[32:36]=w,h,frame>0,hdr;params[36:38]=.05,500;params[38:40]=jx/w,jy/h;program['u_taa'].write(params.tobytes())
        colour.use(0);z.use(1);targets[1-frame%2][0].use(2);targets[1-frame%2][1].use(3);fbos[frame%2].use()
        query=ctx.query(time=True)
        with query:vao.render(vertices=3)
        out=np.frombuffer(fbos[frame%2].read(components=4,dtype='f4'),dtype='f4').reshape(h,w,4)[:,:,0]
        times.append(query.elapsed/1e6)
        if frame>=64:
            outputs.append(out.copy())
            history=np.frombuffer(fbos[frame%2].read(attachment=1,components=4,dtype='f4'),dtype='f4').reshape(h,w,4)
            accepted.append(float((history[:,:,3]>.05).mean()))
            if flat:reference=np.full((h,w),.3 if hdr else .3**2.2)
            else:
                # Integrate true coverage over each output pixel, without render jitter.
                coverage=np.zeros((h,w))
                for sy in range(8):
                    for sx in range(8):coverage+=(np.mod(xx+(sx+.5)/8-.5+camera+.41*(yy+(sy+.5)/8-.5),11.)<.7)/64
                reference=coverage*(fg if hdr else fg**2.2)+(1-coverage)*(bg if hdr else bg**2.2)
            linear=out if hdr else np.maximum(out,0)**2.2
            # Compare the signal reaching the display, including HDR compression.
            if hdr:linear=np.maximum(linear,0)/(1+np.maximum(linear,0));reference=reference/(1+reference)
            errors.append(float(np.abs(linear[8:-8,8:-8]-reference[8:-8,8:-8]).mean()))
        previous=matrix.copy()
        if de_jitter:previous[0,3]=-2*camera/w;previous[1,3]=0
    for f in fbos:f.release()
    for t in [colour,z]+sum(targets,[]):t.release()
    vao.release();program.release()
    return {'coverage_error':float(np.mean(errors)),'gpu_ms_128px':float(np.median(times[16:])), 'temporal_deviation':float(np.std(outputs,axis=0).mean()),'history_acceptance':float(np.mean(accepted))}

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--baseline',type=Path,required=True);a=p.parse_args()
    old=a.baseline.read_text();shaders=Path(__file__).resolve().parents[1]/'assets/shaders'
    new=(shaders/'color/srgb.glsl').read_text()+'\n'+(shaders/'taa/resolve.glsl').read_text()
    result={}
    for name,options in [('static',{}),('moving',dict(moving=True)),('hdr_static',dict(hdr=True)),('hdr_moving',dict(hdr=True,moving=True)),('flat',dict(flat=True))]:
        before,after=run(old,**options),run(new,**options,de_jitter=True);result[name]={'before':before,'after':after}
        if name=='flat':assert after['coverage_error']<.003,'Uniform surface changed'
        elif name=='moving':assert after['coverage_error']<=before['coverage_error']*1.01,'Moving silhouette lost fidelity'
        else:assert after['coverage_error']<before['coverage_error']*.85,'Coverage reconstruction regressed: '+name
        if options.get('hdr'):assert after['history_acceptance']>.95,'HDR history is rejected'
        if name in ('static','hdr_static'):assert after['temporal_deviation']<before['temporal_deviation']*.2,'Stationary silhouette still shimmers'
    print(json.dumps({'gpu':ctx.info['GL_RENDERER'],'cases':result},indent=2))
