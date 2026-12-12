vec3 coefficient(int k,int probe){return GI_PARAMS[16].w>.5?ncGIUnpackSH(texelFetch(GI_FILTERED,ivec2(k,probe),0)):texelFetch(GI_ATLAS,ivec2(k,probe),0).rgb;}
float connection(int a,int b){vec3 delta=ncGIFetch(73,b).xyz-ncGIFetch(73,a).xyz;float distance=length(delta);vec2 m=ncGIMoments(ncGIOct(delta/max(distance,1e-8)),a);float diff=distance-m.x;if(diff<=.025)return 1.;float variance=max(m.y-m.x*m.x,.0001);float visibility=variance/(variance+diff*diff);return visibility*visibility*visibility;}
void main(){
    // Texture rows encode fixed world probes. UV orientation follows the same
    // fullscreen convention as the original atlas, with no camera projection.
    int k=int(floor(v_texcoord.x*9.));int total=int(GI_PARAMS[0+1].w);int probe=clamp(int(floor(v_texcoord.y*float(total))),0,total-1);
    if(ncGIFetch(73,probe).w<.5){frag_color=ncGIPackSH(vec3(0));return;}
    ivec3 counts=ivec3(GI_PARAMS[2].xyz);ivec3 cell=ivec3(probe%counts.x,(probe/counts.x)%counts.y,probe/(counts.x*counts.y));
    float center=12./(GI_PARAMS[16].z+1.);vec3 sum=coefficient(k,probe)*center;float weight=center;
    for(int axis=0;axis<3;++axis)for(int side=-1;side<=1;side+=2){ivec3 next=cell;next[axis]+=side;if(any(lessThan(next,ivec3(0)))||any(greaterThanEqual(next,counts)))continue;int other=next.x+counts.x*(next.y+counts.y*next.z);if(ncGIFetch(73,other).w<.5)continue;float w=connection(probe,other)*connection(other,probe);sum+=coefficient(k,other)*w;weight+=w;}
    frag_color=ncGIPackSH(sum/weight);
}
