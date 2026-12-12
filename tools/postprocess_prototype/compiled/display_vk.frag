#version 450
layout(set=0,binding=0,std140) uniform Params { vec4 values; } params;
layout(set=1,binding=16) uniform texture2D sourceImage;
layout(set=1,binding=48) uniform sampler sourceSampler;
layout(set=1,binding=17) uniform texture2D bloomImage;
layout(set=1,binding=49) uniform sampler bloomSampler;
#define SOURCE sampler2D(sourceImage,sourceSampler)
#define BLOOM sampler2D(bloomImage,bloomSampler)
#define PARAMS params.values
layout(location=0) in vec2 uv;
layout(location=0) out vec4 fragColor;
// Linear HDR input. Standalone experiment, not yet a NoContent render pass.
vec3 nc_grade(vec3 hdr, float exposure, float contrast, float vibrance) {
    vec3 c=max(hdr,vec3(0.0))*max(exposure,0.0);
    c=c/(vec3(1.0)+c);
    c=clamp((c-0.5)*contrast+0.5,0.0,1.0);
    float lum=dot(c,vec3(0.2126,0.7152,0.0722));
    float span=max(c.r,max(c.g,c.b))-min(c.r,min(c.g,c.b));
    c=clamp(mix(vec3(lum),c,1.0+vibrance*(1.0-span)),0.0,1.0);
    return mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),c));
}

void main(){vec4 c=texture(SOURCE,uv);vec3 bloom=texture(BLOOM,uv).rgb*PARAMS.w;fragColor=vec4(nc_grade(c.rgb+bloom,PARAMS.x,PARAMS.y,PARAMS.z),c.a);}