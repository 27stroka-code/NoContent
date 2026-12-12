// Screen buffers contain linear irradiance with a shared exponent, never albedo.
// Alpha zero marks no geometry; other alpha values encode an integer exponent.
vec4 ncGIPack(vec3 e){float exponent=clamp(ceil(log2(max(max(max(e.r,e.g),e.b),1e-20))),-32.0,63.0);return vec4(clamp(e/exp2(exponent),0.0,1.0),(exponent+64.0)/255.0);}
vec3 ncGIUnpack(vec4 e){return e.rgb*exp2(floor(e.a*255.0+.5)-64.0);}
float ncGIDepth(vec2 uv){return dot(texture(GI_DEPTH,uv),vec4(1.0,1.0/255.0,1.0/65025.0,1.0/16581375.0));}
vec3 ncGISurfaceNormal(vec2 uv){vec2 f=texture(GI_NORMAL,uv).rg*2.0-1.0;vec3 n=vec3(f,1.0-abs(f.x)-abs(f.y));float t=clamp(-n.z,0.0,1.0);n.xy+=mix(vec2(t),vec2(-t),greaterThanEqual(n.xy,vec2(0)));return normalize(mat3(GI_PARAMS[11].xyz,GI_PARAMS[12].xyz,GI_PARAMS[13].xyz)*normalize(n));}
vec3 ncGISurfacePosition(vec2 uv,float depth){vec2 ndc=uv*2.0-1.0;if(GI_PARAMS[15].w>.5)ndc.y=-ndc.y;vec4 p=mat4(GI_PARAMS[7],GI_PARAMS[8],GI_PARAMS[9],GI_PARAMS[10])*vec4(ndc,depth*2.0-1.0,1.0);return p.xyz/p.w;}
vec2 ncGIScreenUV(vec3 p){vec4 clip=mat4(GI_PARAMS[3],GI_PARAMS[4],GI_PARAMS[5],GI_PARAMS[6])*vec4(p,1);vec2 uv=clip.xy/clip.w*.5+.5;if(GI_PARAMS[15].w>.5)uv.y=1.0-uv.y;return uv;}
// Filtering is cached in probe space; camera position never selects a new kernel.
vec3 ncGIFilteredIrradiance(vec3 position,vec3 normal){return ncWorldIrradiance(position,normal);}
