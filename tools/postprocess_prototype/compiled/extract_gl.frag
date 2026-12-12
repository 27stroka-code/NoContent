#version 410
uniform vec4 u_params;
uniform sampler2D u_source;
uniform sampler2D u_bloom;
#define SOURCE u_source
#define BLOOM u_bloom
#define PARAMS u_params
layout(location=0) in vec2 uv;
layout(location=0) out vec4 fragColor;
// Two separable passes on a downsampled HDR target. Preserve linear radiance.
vec3 nc_bright(vec3 hdr, float threshold, float knee) {
    hdr=max(hdr,vec3(0.0));
    float peak=max(hdr.r,max(hdr.g,hdr.b));
    float k=max(knee,0.0001);
    float s=clamp(peak-threshold+k,0.0,2.0*k);
    float contribution=max(peak-threshold,s*s/(4.0*k));
    return hdr*(contribution/max(peak,0.0001));
}
vec3 nc_blur(sampler2D source, vec2 uv, vec2 stepUV) {
    vec3 sum=texture(source,uv).rgb*0.227027;
    sum+=(texture(source,uv+stepUV*1.384615).rgb+texture(source,uv-stepUV*1.384615).rgb)*0.316216;
    sum+=(texture(source,uv+stepUV*3.230769).rgb+texture(source,uv-stepUV*3.230769).rgb)*0.070270;
    return sum;
}

void main(){fragColor=vec4(nc_bright(texture(SOURCE,uv).rgb,PARAMS.x,PARAMS.y),1);}