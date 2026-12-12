// The scene is still ungraded here. Only the uppermost pane samples the world.
// UI text, glyphs and hit regions are rendered afterwards at display resolution.
vec3 workspaceGlass(vec3 scene, vec2 uv) {
    vec2 canvas = GLASS[0].xy;
    vec2 unit = 1.0 / canvas;
    vec2 p = uv * canvas;
    // The blit vertex shader already maps both backends into top-left UVs.
    float shadow = 0.0;
    bool quality = GLASS[0].z > 1.5;
    for (int i = int(GLASS[0].w)-1; i>=0; --i) {
        vec4 r = GLASS[1+i*2], state = GLASS[2+i*2];
        vec2 halfSize = r.zw*.5;
        vec2 local = p-r.xy-halfSize;
        vec2 box = abs(local)-halfSize;
        if (max(box.x,box.y)>14.) continue;
        float radius = min(state.x,min(halfSize.x,halfSize.y));
        vec2 q = box+radius;
        vec2 corner = max(q,0.);
        float d = length(corner)+min(max(q.x,q.y),0.)-radius;
        if(d>0.){
            shadow=max(shadow,(1.-smoothstep(0.,13.,d))*state.y*(.09+.13*state.z));
            continue;
        }
        vec2 normal = sign(local)*(length(corner)>.001 ? normalize(corner) :
                      (q.x>q.y ? vec2(1,0) : vec2(0,1)));
        float bend = 1.-smoothstep(0.,8.,-d);
        vec2 center=uv-unit*normal*bend*(quality ? 3.2+state.w*1.6 : 1.);
        vec2 delta=unit*(quality ? 3.8+state.w*1.8 : 1.6);
        vec3 blur=textureLod(SOURCE,center,0.).rgb*4.;
        blur+=textureLod(SOURCE,center+delta,0.).rgb+textureLod(SOURCE,center-delta,0.).rgb;
        delta.x=-delta.x;
        blur+=textureLod(SOURCE,center+delta,0.).rgb+textureLod(SOURCE,center-delta,0.).rgb;
        if(quality){
            vec2 off=delta*vec2(1.65,0.);
            blur+=textureLod(SOURCE,center+off,0.).rgb+textureLod(SOURCE,center-off,0.).rgb;
            off=delta*vec2(0.,1.65);
            blur+=textureLod(SOURCE,center+off,0.).rgb+textureLod(SOURCE,center-off,0.).rgb;
            // Rotated inner ring keeps small details from showing through labels.
            vec2 inner=delta*vec2(.80,.32);
            blur+=textureLod(SOURCE,center+inner,0.).rgb+textureLod(SOURCE,center-inner,0.).rgb;
            inner=vec2(-inner.y,inner.x);
            blur+=textureLod(SOURCE,center+inner,0.).rgb+textureLod(SOURCE,center-inner,0.).rgb;
            blur/=16.;
        }else blur*=.125;
        float luma=dot(blur,vec3(.2126,.7152,.0722));
        vec3 frost=mix(blur,vec3(luma),.42);
        frost*=1.-.44*smoothstep(.35,.9,luma);
        return mix(scene,frost,state.y)*(1.-shadow);
    }
    return scene*(1.-shadow);
}
