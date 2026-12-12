// Shared GL4.1 / Vulkan code. RGBA32F world atlas, SH2 Lambert irradiance,
// octahedral directional distance moments, visibility-weighted interpolation.
vec3 ncGIUnpackSH(vec4 e){return (e.rgb*2.0-1.0)*exp2(floor(e.a*255.0+.5)-64.0);}
vec4 ncGIPackSH(vec3 v){float e=clamp(ceil(log2(max(max(max(abs(v.x),abs(v.y)),abs(v.z)),1e-20))),-32.,63.);return vec4(clamp(v/exp2(e)*.5+.5,0.,1.),(e+64.)/255.);}
vec4 ncGIFetch(int column,int probe){if(column<9&&GI_PARAMS[15].z>.5)return vec4(ncGIUnpackSH(texelFetch(GI_FILTERED,ivec2(column,probe),0)),0);return texelFetch(GI_ATLAS,ivec2(column,probe),0);}
float ncGIQuantizationDither(vec2 pixel){return (fract(52.9829189*fract(dot(pixel,vec2(.06711056,.00583715))))-.5)/255.0;}
vec2 ncGIOct(vec3 d){d/=max(abs(d.x)+abs(d.y)+abs(d.z),1e-8);if(d.z<0.0)d.xy=(1.0-abs(d.yx))*mix(vec2(-1.0),vec2(1.0),greaterThanEqual(d.xy,vec2(0.0)));return d.xy;}
vec2 ncGIDepthTap(ivec2 p,int probe){
    if(p.x<0){p.x=0;p.y=7-p.y;}else if(p.x>7){p.x=7;p.y=7-p.y;}
    if(p.y<0){p.y=0;p.x=7-p.x;}else if(p.y>7){p.y=7;p.x=7-p.x;}
    return ncGIFetch(9+p.x+p.y*8,probe).rg;
}
vec2 ncGIMoments(vec2 oct,int probe){vec2 uv=(oct*.5+.5)*8.0-.5;ivec2 lo=ivec2(floor(uv));vec2 f=fract(uv);
    return mix(mix(ncGIDepthTap(lo,probe),ncGIDepthTap(lo+ivec2(1,0),probe),f.x),mix(ncGIDepthTap(lo+ivec2(0,1),probe),ncGIDepthTap(lo+ivec2(1,1),probe),f.x),f.y);}
vec3 ncWorldIrradiance(vec3 position,vec3 normal){
    if(GI_PARAMS[0].w<0.5)return vec3(0.0);
    vec3 volumeMax=GI_PARAMS[0].xyz+GI_PARAMS[1].xyz*(GI_PARAMS[2].xyz-vec3(1.0));
    // Walls often lie exactly on the declared volume boundary. Interpolated
    // positions can straddle it by a few ULPs; a hard reject creates a mesh of
    // black pixels. Continue the clamped field through a narrow, smooth border.
    vec3 outside=max(max(GI_PARAMS[0].xyz-vec3(.12)-position,position-volumeMax-vec3(.12)),vec3(0));
    float boundaryWeight=1.-smoothstep(0.,.12,max(outside.x,max(outside.y,outside.z)));
    if(boundaryWeight<=0.)return vec3(0.0);
    ivec3 counts=ivec3(GI_PARAMS[2].xyz);vec3 biased=position+normal*0.06;
    vec3 grid=clamp((biased-GI_PARAMS[0].xyz)/GI_PARAMS[1].xyz,vec3(0.0),vec3(counts-1));
    ivec3 base=min(ivec3(grid),counts-2);vec3 f=grid-vec3(base);f=f*f*(3.0-2.0*f);
    float sh[9];sh[0]=.282094792;sh[1]=.488602512*normal.y;sh[2]=.488602512*normal.z;sh[3]=.488602512*normal.x;
    sh[4]=1.09254843*normal.x*normal.y;sh[5]=1.09254843*normal.y*normal.z;sh[6]=.315391565*(3.0*normal.z*normal.z-1.0);sh[7]=1.09254843*normal.x*normal.z;sh[8]=.546274215*(normal.x*normal.x-normal.y*normal.y);
    vec3 sum=vec3(0.0);float total=0.0;
    // Keep the spatial interpolation continuous at every quality level. Budget
    // pressure reduces angular SH order, never splits the cell into tetrahedra.
    int coefficients=GI_PARAMS[2].w>.5?4:9;
    for(int k=0;k<8;++k){ivec3 corner=ivec3(k&1,(k>>1)&1,(k>>2)&1);
        ivec3 cell=base+corner;int index=cell.x+counts.x*(cell.y+counts.y*cell.z);
        vec4 probe=ncGIFetch(73,index);if(probe.w<0.5)continue;
        vec3 delta=biased-probe.xyz;float distance=length(delta);vec3 direction=delta/max(distance,1e-8);vec2 oct=ncGIOct(direction);
        vec2 moments=ncGIMoments(oct,index);float difference=distance-moments.x;float variance=max(moments.y-moments.x*moments.x,.0001);
        float visibility=difference<=.025?1.0:pow(variance/(variance+difference*difference),3.0);
        vec3 tri=mix(1.0-f,f,vec3(corner));float facing=clamp(.5+.5*dot(normal,normalize(probe.xyz-position+vec3(1e-8))),0.0,1.0);
        float weight=tri.x*tri.y*tri.z*visibility*max(.01,facing*facing);
        vec3 e=vec3(0.0);for(int coefficient=0;coefficient<coefficients;++coefficient)e+=ncGIFetch(coefficient,index).rgb*sh[coefficient];sum+=max(e,vec3(0.0))*weight;total+=weight;
    }
    return total>1e-5?sum/total*boundaryWeight:vec3(0.0);
}
