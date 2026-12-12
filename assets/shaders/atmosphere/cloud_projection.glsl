// Clouds and their ground shadows query one world-space layer.
float cloudHash(ivec2 p){
    uint h=uint(p.x)*0x9e3779b1u+uint(p.y)*0x85ebca77u;
    h^=h>>16; h*=0x7feb352du; h^=h>>15; h*=0x846ca68bu; h^=h>>16;
    return float(h>>8u)/16777216.;
}

float cloudNoise(vec2 p){
    ivec2 cell=ivec2(floor(p));
    vec2 u=fract(p);
    u=u*u*(3.-2.*u);
    return mix(mix(cloudHash(cell),cloudHash(cell+ivec2(1,0)),u.x),
               mix(cloudHash(cell+ivec2(0,1)),cloudHash(cell+ivec2(1,1)),u.x),u.y);
}

float cloudDensity(vec2 position){
    vec2 p=position/48.+vec2(7.61,3.94);
    float warp=cloudNoise(p*.66-vec2(4,0));
    p+=warp*vec2(.95,-.62);
    const mat2 nextOctave=mat2(1.72,1.11,-1.11,1.72);
    float density=0., weight=.53;
    for(int i=0;i<5;++i){
        density+=weight*cloudNoise(p);
        p=nextOctave*p+vec2(.83,1.62);
        weight*=.49;
    }
    return density;
}

vec3 worldAt(vec2 uv,float depth){
    vec4 p=mat4(PARAMS[0],PARAMS[1],PARAMS[2],PARAMS[3])*vec4(uv.x*2.-1.,1.-uv.y*2.,depth*2.-1.,1.);
    return p.xyz/p.w;
}

float directSunVisibility(vec3 world){
    vec4 clip=mat4(PARAMS[4],PARAMS[5],PARAMS[6],PARAMS[7])*vec4(world,1.);
    vec3 p=clip.xyz/clip.w*.5+.5;
    if(any(lessThan(p,vec3(0)))||any(greaterThan(p,vec3(1))))return 1.;
    vec2 uv=PARAMS[11].xy+p.xy*PARAMS[11].zw;
    #ifdef IS_VULKAN
    uv.y=1.-uv.y;
    #endif
    return texture(SHADOW,vec3(uv,p.z-.00025));
}

void main(){
    vec2 uv=v_texcoord;
    vec4 source=texture(CURRENT,uv);
    float depth=texture(DEPTH,uv).r;
    vec3 world=worldAt(uv,depth);
    vec3 eye=PARAMS[8].xyz;
    vec3 origin=PARAMS[10].xyz;
    float altitude=PARAMS[10].w;
    vec3 sun=normalize(PARAMS[9].xyz);

    if(depth>=.9999999){
        vec3 ray=normalize(world-eye);
        float horizon=smoothstep(.085,.25,ray.y);
        if(horizon<=0. || eye.y+origin.y>=altitude){
            frag_color=source;
            return;
        }
        vec2 cloudAt=eye.xz+origin.xz+ray.xz*((altitude-eye.y-origin.y)/ray.y);
        float density=cloudDensity(cloudAt);
        float opacity=smoothstep(.465,.56,density)*horizon;
        float shade=smoothstep(.49,.68,cloudDensity(cloudAt+14.*sun.xz));
        vec3 white=mix(vec3(1.,.998,.984),vec3(.79,.825,.87),shade);
        frag_color=vec4(mix(source.rgb,white,opacity),source.a);
        return;
    }

    vec3 normal=cross(dFdx(world),dFdy(world));
    normal/=max(length(normal),.000001);
    if(dot(normal,eye-world)<0.)normal=-normal;

    float distanceToEye=length(world-eye),farClip=PARAMS[8].w;
    float distanceFade=1.-smoothstep(.72*farClip,farClip,distanceToEye);
    float verticalGap=altitude-world.y-origin.y;
    if(verticalGap<=0. || distanceFade<=0.){
        frag_color=source;
        return;
    }
    vec2 cloudAt=world.xz+origin.xz+sun.xz*(verticalGap/max(.1,sun.y));
    float density=cloudDensity(cloudAt);
    float coverage=smoothstep(.405,.625,density);
    float foliage=smoothstep(.012,.10,source.g-max(source.r,source.b));
    float facing=smoothstep(.04,.54,dot(normal,sun));
    // Thin blades use upward shading normals, while depth sees their sides.
    facing=mix(facing,1.,foliage*.70);
    float direct=facing*directSunVisibility(world+normal*.04);
    float occlusion=coverage*direct*distanceFade;
    float sunlight=direct*(1.-coverage);

    vec3 linearColor=pow(max(source.rgb,vec3(0)),vec3(2.2));
    const vec3 luminanceWeights=vec3(.2126,.7152,.0722);
    float luminance=dot(linearColor,luminanceWeights);
    float saturation=1.+foliage*mix(.17,.34,sunlight)*distanceFade;
    linearColor=max(vec3(0),mix(vec3(luminance),linearColor,saturation));

    // Warm light and cool fill meet at the actual edge of the cloud shadow.
    const vec3 goldenSun=vec3(1.23,1.17,.80);
    const float sunWarmth=.22;
    const vec3 neutralSun=vec3(dot(goldenSun,luminanceWeights));
    vec3 sunBalance=mix(neutralSun,goldenSun,sunWarmth);
    vec3 balance=mix(vec3(.90,1.015,1.12),sunBalance,sunlight);
    float highlightProtection=1.-.56*smoothstep(.55,1.,luminance);
    balance=mix(vec3(1),balance,distanceFade*highlightProtection);
    vec3 transmission=vec3(1.)-occlusion*vec3(.34,.30,.24);
    frag_color=vec4(pow(linearColor*balance*transmission,vec3(1./2.2)),source.a);
}

