float ncWaterDetail(vec3 world,vec3 eye){
    return 1.-smoothstep(NC_SURFACE.z,NC_SURFACE.w,length(eye-world));
}
vec3 ncWaterNormal(vec3 normal,vec3 world,vec3 eye){
    if(NC_SURFACE.x<.5)return normal;
    float detail=ncWaterDetail(world,eye),time=NC_SURFACE.y;
    vec2 p=world.xz;
    float broad=dot(p,vec2(1.7,1.1))+time*.7;
    float crossWave=dot(p,vec2(-2.2,3.4))-time*1.1;
    float fine=dot(p,vec2(12.3,-8.1))+time*2.3;
    float finer=dot(p,vec2(21.1,17.3))-time*1.6;
    // Fade frequencies that cannot be resolved at the current pixel footprint.
    float filterA=1.-smoothstep(.5,2.5,max(abs(dFdx(fine)),abs(dFdy(fine))));
    float filterB=1.-smoothstep(.5,2.5,max(abs(dFdx(finer)),abs(dFdy(finer))));
    vec2 slope=.018*cos(broad)*vec2(1.7,1.1)+.009*cos(crossWave)*vec2(-2.2,3.4);
    slope+=detail*(.0018*cos(fine)*vec2(12.3,-8.1)*filterA+.0007*cos(finer)*vec2(21.1,17.3)*filterB);
    return normalize(normal-vec3(slope.x,0,slope.y)*(1.65*detail));
}
float ncWaterAlpha(float alpha,vec3 world,vec3 eye,vec3 normal){
    if(NC_SURFACE.x<.5)return alpha;
    float detail=ncWaterDetail(world,eye);
    float cosine=abs(dot(normalize(eye-world),normal));
    float fresnel=.0204+.9796*pow(1.-clamp(cosine,0.,1.),5.);
    // Retain the mesh's original shoreline alpha. Close-up transparency and
    // grazing reflection gradually give way to a more opaque, graphic surface.
    return clamp(alpha*mix(1.32,.70+.90*fresnel,detail),0.,.96);
}
vec3 ncWaterRadiance(vec3 color,vec3 world,vec3 eye,vec3 normal){
    if(NC_SURFACE.x<.5)return color;
    float detail=ncWaterDetail(world,eye);vec3 view=normalize(eye-world);
    float fresnel=.0204+.9796*pow(1.-clamp(abs(dot(normal,view)),0.,1.),5.);
    vec3 reflected=reflect(-view,normal);
    vec3 sky=mix(vec3(.34,.49,.62),vec3(.10,.28,.50),smoothstep(0.,1.,reflected.y))*1.8;
    return mix(color,sky,min(.9,fresnel*detail));
}
