vec4 packDepth(float d){vec3 e=fract(min(d,.9999999)*vec3(1.,255.,65025.));e-=e.yzz*vec3(1./255.,1./255.,0.);return vec4(e,0.);}
// Recover the byte digits before decoding: RGBA16F cannot represent n/255 exactly.
float unpackDepth(vec4 e){return dot(floor(e.rgb*255.+.5)/255.,vec3(1.,1./255.,1./65025.));}
float linearDepth(float d){float n=PARAMS[9].x,f=PARAMS[9].y;return 2.*n*f/(f+n-(2.*d-1.)*(f-n));}
vec3 toYCC(vec3 c){return vec3(dot(c,vec3(.25,.5,.25)),.5*(c.r-c.b),-.25*c.r+.5*c.g-.25*c.b);}
vec3 fromYCC(vec3 c){return vec3(c.x+c.y-c.z,c.x+c.z,c.x-c.y-c.z);}
vec3 ncTAALinear(vec3 c){return PARAMS[8].w>.5?max(c,vec3(0)):ncSrgbToLinear(c);}
vec3 ncTAAOutput(vec3 c){return PARAMS[8].w>.5?max(c,vec3(0)):ncLinearToSrgb(c);}
// Explicit bilinear reconstruction, independent of the scene target sampler.
// The history is stored on the stable output grid, not on the jittered grid.
vec4 sampleCurrent(vec2 uv,ivec2 size){
    vec2 p=uv*vec2(size)-.5;ivec2 origin=ivec2(floor(p));vec2 f=fract(p);
    vec4 a=texelFetch(CURRENT,clamp(origin,ivec2(0),size-1),0);
    vec4 b=texelFetch(CURRENT,clamp(origin+ivec2(1,0),ivec2(0),size-1),0);
    vec4 c=texelFetch(CURRENT,clamp(origin+ivec2(0,1),ivec2(0),size-1),0);
    vec4 d=texelFetch(CURRENT,clamp(origin+ivec2(1,1),ivec2(0),size-1),0);
    return mix(mix(a,b,f.x),mix(c,d,f.x),f.y);
}
void main(){
    ivec2 size=ivec2(PARAMS[8].xy),pixel=clamp(ivec2(v_texcoord*vec2(size)),ivec2(0),size-1);vec2 uv=(vec2(pixel)+.5)/vec2(size);vec2 sampleUV=uv+PARAMS[9].zw;vec4 current=sampleCurrent(sampleUV,size);float depth=texelFetch(DEPTH,pixel,0).r;outDepth=packDepth(depth);frag_color=current;
    // Cover high-contrast diagonal edges even when history is rejected (camera
    // cuts, moving objects, or thin geometry crossing a pixel).
    ivec2 maxPixel=size-1;
    vec3 left=texelFetch(CURRENT,clamp(pixel-ivec2(1,0),ivec2(0),maxPixel),0).rgb;
    vec3 right=texelFetch(CURRENT,clamp(pixel+ivec2(1,0),ivec2(0),maxPixel),0).rgb;
    vec3 up=texelFetch(CURRENT,clamp(pixel-ivec2(0,1),ivec2(0),maxPixel),0).rgb;
    vec3 down=texelFetch(CURRENT,clamp(pixel+ivec2(0,1),ivec2(0),maxPixel),0).rgb;
    const vec3 luma=vec3(.2126,.7152,.0722);
    vec2 gradient=vec2(dot(right-left,luma),dot(down-up,luma));
    vec2 magnitude=abs(gradient);
    float diagonal=min(magnitude.x,magnitude.y);
    float peak=max(dot(current.rgb,luma),max(max(dot(left,luma),dot(right,luma)),max(dot(up,luma),dot(down,luma))));
    float spatial=smoothstep(.018,.09,diagonal/max(.22,peak));
    vec3 edgeColour=current.rgb;
    if(spatial>0.){
        vec2 tangent=normalize(vec2(-gradient.y,gradient.x));
        vec2 stepUV=tangent*.8/vec2(size);
        vec3 a=ncTAALinear(sampleCurrent(sampleUV-stepUV,size).rgb);
        vec3 b=ncTAALinear(sampleCurrent(sampleUV+stepUV,size).rgb);
        edgeColour=ncTAAOutput(mix(ncTAALinear(current.rgb),(a+b)*.5,spatial*.72));
    }
    frag_color=vec4(edgeColour,current.a);
    if(PARAMS[8].z<.5)return;
    vec4 world=mat4(PARAMS[0],PARAMS[1],PARAMS[2],PARAMS[3])*vec4(sampleUV.x*2.-1.,1.-sampleUV.y*2.,depth*2.-1.,1.);world/=world.w;
    vec4 clip=mat4(PARAMS[4],PARAMS[5],PARAMS[6],PARAMS[7])*world;if(clip.w<=0.)return;vec3 ndc=clip.xyz/clip.w;vec2 previousUV=vec2(ndc.x*.5+.5,.5-ndc.y*.5);if(any(lessThan(previousUV,vec2(0)))||any(greaterThanEqual(previousUV,vec2(1))))return;
    // Validate the same four taps used for colour reconstruction. A nearest
    // depth test rejects valid subpixel coverage whenever jitter crosses an edge.
    vec2 historyPixel=previousUV*vec2(size)-.5;
    ivec2 origin=ivec2(floor(historyPixel));vec2 fraction=fract(historyPixel);
    float expected=linearDepth(clamp(ndc.z*.5+.5,0.,.9999999));
    // Coverage can switch between the foreground and background within one pixel.
    // Retain either surface only when it still exists in the current 3x3 footprint.
    float depthLo=1e20,depthHi=0.;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
        float d=linearDepth(texelFetch(DEPTH,clamp(pixel+ivec2(x,y),ivec2(0),size-1),0).r);
        depthLo=min(depthLo,d);depthHi=max(depthHi,d);
    }
    float depthScale=expected/max(linearDepth(depth),.0001);
    depthLo*=depthScale;depthHi*=depthScale;
    float support=0.;vec3 oldColour=vec3(0);
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec2 tap=clamp(origin+ivec2(x,y),ivec2(0),size-1);
        float oldDepth=unpackDepth(texelFetch(HISTORY_DEPTH,tap,0));
        float oldDistance=linearDepth(oldDepth);
        float compatible=(abs(oldDistance-expected)<=max(.02,expected*.002)||
            abs(oldDistance-depthLo)<=max(.02,depthLo*.002)||
            abs(oldDistance-depthHi)<=max(.02,depthHi*.002))?1.:0.;
        float b=(x==0?1.-fraction.x:fraction.x)*(y==0?1.-fraction.y:fraction.y)*compatible;
        oldColour+=texelFetch(HISTORY,tap,0).rgb*b;support+=b;
    }
    if(support<.05)return;
    vec3 lo=vec3(1e8),hi=vec3(-1e8),mean=vec3(0),second=vec3(0);for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){vec3 c=toYCC(ncTAALinear(texelFetch(CURRENT,clamp(pixel+ivec2(x,y),ivec2(0),size-1),0).rgb));lo=min(lo,c);hi=max(hi,c);mean+=c/9.;second+=c*c/9.;}
    vec3 sigma=sqrt(max(second-mean*mean,vec3(0)));vec3 history=toYCC(ncTAALinear(oldColour/support));history=clamp(history,max(lo,mean-sigma*1.75),min(hi,mean+sigma*1.75));
    vec3 fresh=toYCC(ncTAALinear(current.rgb));
    float motion=length((previousUV-uv)*vec2(size));
    // Spatial contrast is not a lighting change: preserve history on thin edges.
    // Uniform flashes still lose history immediately; depth rejection stays active.
    float reactive=max(0.,abs(history.x-fresh.x)-sigma.x*1.5)/max(.05,max(history.x,fresh.x));
    // Avoid repeatedly resampling thin moving silhouettes into a soft trail.
    // Interior surfaces retain the original accumulation strength.
    float motionScale=(depthHi-depthLo)>max(.02,expected*.002)?4.:.025;
    float weight=.94*exp(-motion*motionScale)*(1.-clamp(reactive*2.,0.,.95))*smoothstep(.05,.35,support);
    vec3 covered=toYCC(ncTAALinear(edgeColour));
    outDepth.a=weight;frag_color=vec4(ncTAAOutput(fromYCC(mix(covered,history,weight))),current.a);
}
