void main(){vec2 uv=v_texcoord;float d=ncGIDepth(uv);if(d>=1.0){frag_color=vec4(0);return;}vec3 p=ncGISurfacePosition(uv,d),n=ncGISurfaceNormal(uv);frag_color=ncGIPack(ncWorldIrradiance(p,n));}
