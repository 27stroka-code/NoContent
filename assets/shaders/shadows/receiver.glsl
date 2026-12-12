// Receiver-plane depth for every PCF tap. Comparing all taps against the centre
// depth produces stripes on sloped receivers, especially with large sun volumes.
float shadowCalculationAux(int shadowMapIndex, Shadow shadowConf, float NdotL) {
    vec3 p=shadowConf.lightProjPos.xyz/shadowConf.lightProjPos.w;
    p=p*.5+.5;
    vec3 dx=dFdx(p),dy=dFdy(p);
    float determinant=dx.x*dy.y-dx.y*dy.x;
    vec2 slope=vec2(0);
    if(abs(determinant)>1e-20)
        slope=vec2(dy.y*dx.z-dx.y*dy.z,dx.x*dy.z-dy.x*dx.z)/determinant;
    vec2 texel=1./shadowConf.mapSize;
    // Cover the half-texel comparison footprint, not the full multi-tap kernel.
    float bias=max(max(shadowConf.maxBias*(1.-NdotL),shadowConf.minBias),
                   .5*dot(abs(slope),texel)+.0000002);
    vec2 lo=.5*texel,hi=1.-lo;
    int radius=clamp(int(NC_PCF_QUALITY),0,3);
    float shadow=0.;
    for(int x=-radius;x<=radius;++x)for(int y=-radius;y<=radius;++y){
        vec2 uv=clamp(p.xy+vec2(x,y)*texel,lo,hi);
        float tapDepth=p.z+dot(slope,uv-p.xy);
        shadow+=shadowCompare(shadowMapIndex,tapDepth,bias,uv);
    }
    float taps=float(2*radius+1);
    return p.z>1.?0.:shadow/(taps*taps);
}
