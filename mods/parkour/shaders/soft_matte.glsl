// Parkour colour extension, linear RGB in/out. PBR supplies rough diffuse
// lighting and shadows; this hook is not a replacement BRDF or fake GI.
vec3 nc_surface_color_v0(vec3 linear_color, vec3 world_position) {
    vec3 c = max(linear_color, vec3(0.0));
    float y = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float chroma = max(c.r, max(c.g,c.b)) - min(c.r,min(c.g,c.b));
    float weight = smoothstep(0.02,0.22,chroma);
    // Achromatic fog and pale bevel highlights stay neutral. Full-spectrum
    // colour is retained: there is no forced warm/cold or purple/green split.
    c = mix(vec3(y),c,1.0 + 0.065 * weight);
    c = max(c,vec3(0.0));
    float gain = mix(0.90,1.03,smoothstep(0.015,0.55,y));
    c *= gain;
    // Luminance-preserving shoulder avoids clipping saturated highlights
    // independently per channel. The existing display conversion runs once.
    float peak = max(c.r,max(c.g,c.b));
    c /= 1.0 + 0.14 * max(0.0,peak - 0.72);
    return c;
}
