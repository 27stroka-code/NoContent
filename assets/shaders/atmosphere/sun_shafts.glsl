vec3 worldAt(vec2 uv,float depth){
    vec4 w=mat4(PARAMS[0],PARAMS[1],PARAMS[2],PARAMS[3])*vec4(uv.x*2.-1.,1.-uv.y*2.,depth*2.-1.,1.);
    return w.xyz/w.w;
}
float sceneDistance(vec2 uv){return length(worldAt(uv,texture(DEPTH,uv).r)-PARAMS[8].xyz);}
float encodedDistance(float distance){return clamp(log2(1.+distance)/log2(1.+PARAMS[12].w),0.,1.);}
float sunVisibility(vec3 world){
    vec4 clip=mat4(PARAMS[4],PARAMS[5],PARAMS[6],PARAMS[7])*vec4(world,1);
    vec3 p=clip.xyz/clip.w*.5+.5;
    if(any(lessThan(p,vec3(0)))||any(greaterThan(p,vec3(1))))return 1.;
    vec2 uv=PARAMS[11].xy+p.xy*PARAMS[11].zw;
    #ifdef IS_VULKAN
    uv.y=1.-uv.y;
    #endif
    return texture(SHADOW,vec3(uv,p.z-.0001));
}
vec3 surfaceTangent(vec2 uv,vec2 stepUV,float depth,vec3 world){
    vec2 a=uv-stepUV,b=uv+stepUV;
    float da=texture(DEPTH,clamp(a,vec2(0),vec2(1))).r;
    float db=texture(DEPTH,clamp(b,vec2(0),vec2(1))).r;
    // Use the neighbour on the same side of a depth break. At the viewport
    // boundary, the inward tap still estimates the receiver plane.
    if(any(lessThan(a,vec2(0))))da=2.;
    if(any(greaterThan(b,vec2(1))))db=2.;
    return abs(da-depth)<abs(db-depth)?world-worldAt(a,da):worldAt(b,db)-world;
}
vec3 surfaceNormal(vec2 uv,float depth,vec3 world){
    vec2 pixel=1./PARAMS[12].xy;
    vec3 dx=surfaceTangent(uv,vec2(pixel.x,0),depth,world);
    vec3 dy=surfaceTangent(uv,vec2(0,pixel.y),depth,world);
    vec3 normal=cross(dx,dy);normal/=max(length(normal),.00000001);
    if(dot(normal,PARAMS[8].xyz-world)<0.)normal=-normal;
    return normal;
}
float surfaceSunlight(vec2 screenUV,vec3 world,inout vec3 normal,out float selfShadow){
    selfShadow=0.;
#ifdef RECEIVER_IDS
    vec3 receiver=vec3(0);
    if(PARAMS[13].w>1.5){
        #ifndef IS_VULKAN
        screenUV.y=1.-screenUV.y;
        #endif
        ivec2 size=textureSize(RECEIVER_IDS,0);
        receiver=texelFetch(RECEIVER_IDS,clamp(ivec2(screenUV*vec2(size)),ivec2(0),size-1),0).rgb;
    }
    // The depth neighbours of a blade often belong to the ground or sky.
    // Use the same light-facing normal as the scatter mesh, still testing the real shadow map.
    if(receiver.b>.5)normal=vec3(0.,1.,0.);
    bool hasReceiver=any(greaterThan(receiver,vec3(0)));
#endif
    float facing=max(0.,dot(normal,normalize(PARAMS[9].xyz)));
    mat4 light=mat4(PARAMS[4],PARAMS[5],PARAMS[6],PARAMS[7]);
    vec2 slotSize=vec2(textureSize(SHADOW,0))*PARAMS[11].zw;
    float scale=max(length(vec3(light[0].x,light[1].x,light[2].x)),length(vec3(light[0].y,light[1].y,light[2].y)));
    float worldTexel=2./max(scale*min(slotSize.x,slotSize.y),.00001);
    // A full texel pushes steep receivers across narrow creases in the light map.
    // Keep the original offset for upward-facing terrain and grass.
    float normalScale=mix(.25,1.,smoothstep(.2,.8,abs(normal.y)));
    vec4 clip=light*vec4(world+normal*(PARAMS[20].w*worldTexel*normalScale),1.);
    vec3 p=clip.xyz/clip.w*.5+.5;
    // Transform the receiver plane with the inverse light matrix. Screen
    // derivatives can straddle grass, the player silhouette and the ground.
    vec3 plane=vec3(dot(normal,PARAMS[14].xyz),dot(normal,PARAMS[15].xyz),dot(normal,PARAMS[16].xyz));
    vec2 slope=abs(plane.z)>1e-6?-plane.xy/plane.z:vec2(0);
    vec2 texel=1./max(slotSize,vec2(1));float lightBias=PARAMS[21].w;float bias=max(lightBias*max(1.-facing,.1),.5*dot(abs(slope),texel)+.0000002);
    float incidence=smoothstep(.01,.22,facing);
    float visibility=0.;
    for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y){
        vec2 local=clamp(p.xy+vec2(x,y)*texel,.5*texel,1.-.5*texel);
        vec2 uv=PARAMS[11].xy+local*PARAMS[11].zw;
        #ifdef IS_VULKAN
        uv.y=1.-uv.y;
        #endif
        float lit=texture(SHADOW,vec3(uv,p.z+dot(slope,local-p.xy)-bias));
        visibility+=lit/9.;
#ifdef LIGHT_IDS
        if(hasReceiver&&lit*incidence<1.){
            vec2 idUV=local;
            #ifdef IS_VULKAN
            idUV.y=1.-idUV.y;
            #endif
            ivec2 size=textureSize(LIGHT_IDS,0);
            vec3 caster=texelFetch(LIGHT_IDS,clamp(ivec2(idUV*vec2(size)),ivec2(0),size-1),0).rgb;
            if(all(equal(caster,receiver)))selfShadow+=(1.-lit*incidence)/9.;
        }
#endif
    }
    if(any(lessThan(p,vec3(0)))||any(greaterThan(p,vec3(1)))){visibility=1.;selfShadow=0.;}
    // Compute the owner's share of the shaded samples. The composite
    // applies shadow coverage once, including at grazing angles.
    float direct=visibility*incidence;
    selfShadow=clamp(selfShadow/max(1.-direct,.001),0.,1.);
    return direct;
}
float cornerOcclusion(vec2 uv,vec3 world,vec3 normal){
    // Fixed, world-radius contact shading. No temporal noise, distant depth
    // discontinuities or screen-border clamps masquerading as nearby walls.
    const float radius=.85;
    vec2 pixel=1./PARAMS[12].xy;
    vec2 worldPerPixel=vec2(length(dFdx(world)),length(dFdy(world)));
    vec2 reach=min(vec2(56.),radius/max(worldPerPixel,vec2(.0001)))*pixel;
    vec3 sun=normalize(PARAMS[9].xyz);float occlusion=0.;
    for(int i=0;i<8;++i){
        float angle=float(i)*.7853981634;
        vec2 direction=vec2(cos(angle),sin(angle));float horizon=0.;
        for(int j=0;j<2;++j){
            vec2 tap=uv+direction*reach*(j==0?.35:1.);
            if(any(lessThanEqual(tap,vec2(0)))||any(greaterThanEqual(tap,vec2(1))))continue;
            float depth=texture(DEPTH,tap).r;if(depth>=.9999999)continue;
            vec3 delta=worldAt(tap,depth)-world;
            float distance=length(delta),height=dot(normal,delta);
            float range=1.-smoothstep(radius*.35,radius,distance);
            vec3 edge=cross(normal,delta);float edgeLength=length(edge);
            // Prefer creases running along the sun, but retain mild contact AO
            // elsewhere. Keep directly sunlit surfaces much less affected.
            float aligned=edgeLength>.0001?abs(dot(edge/edgeLength,sun)):0.;
            float sampleAO=max(0.,height-.025)/max(distance,.025)*range;
            horizon=max(horizon,sampleAO*(.45+.55*aligned));
        }
        occlusion+=horizon;
    }
    return clamp(occlusion/8.,0.,.5);
}
vec3 warmSunlight(vec3 color){
    // 15% red/blue balance, only inside the sun visibility mask. Preserve
    // linear luminance so warmth does not also increase exposure.
    const vec3 luminance=vec3(.2126,.7152,.0722);
    vec3 tinted=color*vec3(1.075,1.,.925);
    return tinted*(dot(color,luminance)/max(dot(tinted,luminance),.000001));
}
float shadowTint(vec3 world){
    if(PARAMS[13].w<.5)return 0.;
    vec4 clip=mat4(PARAMS[4],PARAMS[5],PARAMS[6],PARAMS[7])*vec4(world,1.);
    vec3 p=clip.xyz/clip.w*.5+.5;
    if(any(lessThan(p,vec3(0)))||any(greaterThan(p,vec3(1))))return 0.;
    vec2 uv=p.xy;
    #ifdef IS_VULKAN
    uv.y=1.-uv.y;
    #endif
    ivec2 size=textureSize(CASTER_SIZE,0);
    vec2 coord=uv*vec2(size)-.5, f=fract(coord);ivec2 base=ivec2(floor(coord));
    float result=0.;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        vec4 sampleData=texelFetch(CASTER_SIZE,clamp(base+ivec2(x,y),ivec2(0),size-1),0);
        float weight=(x==0?1.-f.x:f.x)*(y==0?1.-f.y:f.y)*step(.99,sampleData.a);
        result+=sampleData.r*weight;
    }
    return clamp(result*PARAMS[13].z,0.,1.);
}
bool sunlitPoint(vec2 local,out vec3 point){
    // The light-space geometry exists even behind the camera. Fetch a single
    // texel: filtering packed depth across an edge would invent a lit surface.
    if(any(lessThan(local,vec2(0)))||any(greaterThanEqual(local,vec2(1))))return false;
    ivec2 size=textureSize(CASTER_SIZE,0);vec2 uv=local;
    #ifdef IS_VULKAN
    uv.y=1.-uv.y;
    #endif
    ivec2 pixel=clamp(ivec2(uv*vec2(size)),ivec2(0),size-1);
    vec4 geometry=texelFetch(CASTER_SIZE,pixel,0);
    if(geometry.a<.99)return false;
    uv=(vec2(pixel)+.5)/vec2(size);
    #ifdef IS_VULKAN
    uv.y=1.-uv.y;
    #endif
    float depth=dot(geometry.gb,vec2(1.,1./255.));
    vec4 projected=mat4(PARAMS[14],PARAMS[15],PARAMS[16],PARAMS[17])*vec4(uv*2.-1.,depth*2.-1.,1.);
    point=projected.xyz/projected.w;return true;
}
float sunFillFalloff(vec3 world){
    if(PARAMS[18].x<=0.||PARAMS[13].w<.5)return 1.;
    mat4 light=mat4(PARAMS[4],PARAMS[5],PARAMS[6],PARAMS[7]);
    // The shadow image bounds the emitter set, not the receiver domain.
    // Cache cells below a floor or beside a wall can project outside it while
    // still receiving finite reflected light. A full-fill fallback at that
    // boundary interpolates into an artificial glow in otherwise dark corners.
    // Fixed light-space quadrature: the set of sources never changes with the
    // receiver/camera. Sum finite-patch irradiance, not a nearest-point radius.
    const int side=32;
    vec2 scale=vec2(length(vec3(light[0].x,light[1].x,light[2].x)),length(vec3(light[0].y,light[1].y,light[2].y)));
    float area=4./max(scale.x*scale.y*float(side*side),.000001),energy=0.;int valid=0;
    vec2 texel=4./vec2(textureSize(CASTER_SIZE,0));vec3 sun=normalize(PARAMS[9].xyz);
    for(int y=0;y<side;++y)for(int x=0;x<side;++x){
        vec2 uv=(vec2(x,y)+.5)/float(side);vec3 source,dx,dy;
        if(!sunlitPoint(uv,source)||!sunlitPoint(uv+vec2(texel.x,0),dx)||!sunlitPoint(uv+vec2(0,texel.y),dy))continue;
        dx-=source;dy-=source;
        float worldTexel=2.*max(texel.x/max(scale.x,.00001),texel.y/max(scale.y,.00001));
        // Do not fabricate a tilted emitter across a silhouette/depth jump.
        if(length(dx)>worldTexel*8.||length(dy)>worldTexel*8.)continue;
        vec3 n=cross(dx,dy);float lengthN=length(n);if(lengthN<.000001)continue;
        n/=lengthN;if(dot(n,sun)<0.)n=-n;
        ++valid;vec3 delta=world-source;float r2=dot(delta,delta);
        float cosine=max(0.,dot(n,delta)*inversesqrt(max(r2,.0001)));
        energy+=area*cosine/(r2+area/3.14159265);
    }
    if(valid==0)return 1.;
    // Grey diffuse reflectance .45 and the mean receiver-hemisphere factor.
    // Source projected area already includes its cosine toward the sun.
    energy*=.25*PARAMS[19].w*.45/3.14159265;
    float ratio=PARAMS[18].z+(1.-PARAMS[18].z)*(1.-exp(-energy/max(.005,PARAMS[18].y)));
    return mix(1.,ratio,PARAMS[18].x);
}
float smoothSunFill(vec3 world){
    if(PARAMS[18].x<=0.||PARAMS[13].w<.5)return 1.;
    vec3 grid=(world-PARAMS[19].xyz)/PARAMS[20].xyz,counts=PARAMS[21].xyz;
    // Depth reconstruction must not toggle the fill at a wall on the volume
    // boundary. Clamp to the border and fade to fallback over one outer cell.
    vec3 outside=max(max(-grid,grid-(counts-1.)),vec3(0));
    float coverage=1.-smoothstep(0.,1.,max(outside.x,max(outside.y,outside.z)));
    if(coverage<=0.)return 1.;
    grid=clamp(grid,vec3(0),counts-1.);
    ivec3 base=ivec3(floor(min(grid,counts-1.001)));vec3 t=clamp(grid-vec3(base),0.,1.);t=t*t*(3.-2.*t);
    float fill=0.;ivec3 count=ivec3(counts);
    for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec3 at=base+ivec3(x,y,z);
        #ifdef IS_VULKAN
        at.y=count.y-1-at.y;
        #endif
        float weight=(x==0?1.-t.x:t.x)*(y==0?1.-t.y:t.y)*(z==0?1.-t.z:t.z);
        fill+=texelFetch(LIGHT_REACH,ivec2(at.x+at.z*count.x,at.y),0).r*weight;
    }
    return mix(1.,fill,coverage);
}
void main(){
    vec2 uv=v_texcoord;float distance=sceneDistance(uv);
    if(PARAMS[13].x>1.5){
        // Small world-volume atlas; expensive geometry searches are shared by
        // all pixels, independent of camera position, FOV or screen resolution.
        ivec3 count=ivec3(PARAMS[21].xyz);ivec2 pixel=ivec2(gl_FragCoord.xy);
        #ifdef IS_VULKAN
        pixel.y=count.y-1-pixel.y;
        #endif
        ivec3 at=ivec3(pixel.x%count.x,pixel.y,pixel.x/count.x);
        float fill=sunFillFalloff(PARAMS[19].xyz+vec3(at)*PARAMS[20].xyz);
        frag_color=vec4(fill,0,0,1);return;
    }
    if(PARAMS[13].x<.5){
        vec3 ray=normalize(worldAt(uv,texture(DEPTH,uv).r)-PARAMS[8].xyz);
        float length=min(distance,PARAMS[8].w),stepLength=length/PARAMS[13].y;
        float cosine=clamp(dot(ray,normalize(PARAMS[9].xyz)),-1.,1.);
        const float g=.65;
        float phase=(1.-g*g)/(12.5663706*pow(1.+g*g-2.*g*cosine,1.5));
        float density=PARAMS[9].w,energy=0.;
        // Spatial stratification breaks visible integration bands. The sequence
        // is fixed in time; it never creates a travelling/flickering ray pattern.
        float offset=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));
        for(int i=0;i<64;++i){
            float t=(float(i)+offset)*stepLength;
            energy+=sunVisibility(PARAMS[8].xyz+ray*t)*exp(-density*t)*density*stepLength;
        }
        float scattering=clamp(PARAMS[10].w*phase*energy,0.,1.);
        float fill=texture(DEPTH,uv).r<.9999999?smoothSunFill(worldAt(uv,texture(DEPTH,uv).r)):1.;
        // Solar scattering has one fixed colour, so one scalar suffices. Reuse
        // G for diffuse reach; no extra render target or full-resolution search.
        frag_color=vec4(sqrt(scattering),fill,0.,encodedDistance(distance));
        return;
    }
    // Depth-aware reconstruction prevents rays bleeding over foreground edges.
    ivec2 size=textureSize(VOLUME,0);vec2 pixel=uv*vec2(size)-.5,frac=fract(pixel);ivec2 base=ivec2(floor(pixel));
    float encoded=encodedDistance(distance),total=0.,fill=0.;vec3 scattering=vec3(0);
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        vec4 volumeTap=texelFetch(VOLUME,clamp(base+ivec2(x,y),ivec2(0),size-1),0);
        float weight=(x==0?1.-frac.x:frac.x)*(y==0?1.-frac.y:frac.y)*exp(-abs(encoded-volumeTap.a)*100.);
        scattering+=PARAMS[10].rgb*(volumeTap.r*volumeTap.r)*weight;fill+=volumeTap.g*weight;total+=weight;
    }
    scattering/=max(total,.00001);fill/=max(total,.00001);
    vec4 source=texture(CURRENT,uv);vec3 baseColor=pow(max(source.rgb,vec3(0)),vec3(2.2));
    float depth=texture(DEPTH,uv).r;
    vec3 world=worldAt(uv,depth),normal=surfaceNormal(uv,depth,world);
    float selfShadow;
    float sunlight=surfaceSunlight(uv,world,normal,selfShadow);
    if(depth<.9999999){
        // Visibility separates warm sunlight from mostly neutral ambient light.
        // A dark material in direct light must not be mistaken for a shadow.
        float luma=dot(baseColor,vec3(.2126,.7152,.0722));
        float lift=.85+.15*smoothstep(.002,.025,luma);
        // The fill is predominantly grey, with a restrained skylight tint.
        // Floor brightness comes from more ambient energy, not more blue dye.
        float upward=smoothstep(.35,.95,normal.y);
        vec3 coolGain=mix(vec3(.97,1.00,1.03),vec3(.98,1.01,1.04),upward);
        vec3 coolFill=mix(vec3(.048,.052,.060),vec3(.085,.093,.110),upward);
        float falloff=(sunlight>.999||PARAMS[18].x<=0.||PARAMS[13].w<.5)?1.:clamp(fill,PARAMS[18].z,1.);
        // Real transport already accounts for geometry/solid angle. Only the
        // constant ambient fallback and artistic sky fill need this correction.
        falloff=mix(falloff,1.,selfShadow*.55);
        vec3 shadeBase=baseColor*(PARAMS[18].w>.0001?falloff:1.);
        vec3 cool=shadeBase*coolGain+coolFill*(lift*falloff);
        // Neutralise illumination tint, preserving the receiver material hue.
        // The metadata comes from the actual caster geometry in light space.
        const vec3 luminance=vec3(.2126,.7152,.0722);
        vec3 neutral=shadeBase*dot(coolGain,luminance)+vec3(dot(coolFill,luminance))*(lift*falloff);
        neutral*=dot(cool,luminance)/max(dot(neutral,luminance),.000001);
        cool=mix(cool,neutral,shadowTint(world));
        // Small, luminance-preserving warmth adjustment of sunlit surfaces;
        // ambient fill and the sky retain their existing colour balance.
        vec3 warm=warmSunlight(baseColor*1.08+vec3(.045)*lift);
        float contact=cornerOcclusion(uv,world,normal);
        // Occlusion removes ambient fill, never repaints a lit crease black.
        cool*=1.-.85*contact;
        warm*=1.-.16*contact;
        // Lift direct illumination before the Pine display grade. A scalar
        // gain preserves linear RGB ratios and rolls off near the SDR ceiling.
        float peak=max(warm.r,max(warm.g,warm.b));
        warm*=1.+.25*(1.-smoothstep(.65,1.,peak));
        baseColor=mix(cool,warm,sunlight);
    }
    // Retain highlight detail in the engine's LDR world target instead of
    // clipping the sky and the entire sun halo to a large white patch.
    vec3 color=baseColor+(1.-baseColor)*(1.-exp(-scattering));
    color=pow(clamp(color,vec3(0),vec3(1)),vec3(1.0/2.2));
    frag_color=vec4(clamp(color,vec3(0),vec3(1)),source.a);
}
