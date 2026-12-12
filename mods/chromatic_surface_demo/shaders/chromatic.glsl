vec3 nc_surface_color_v0(vec3 linear_color, vec3 world_position) {
    vec3 c = max(linear_color, vec3(0.0));
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float chroma = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    float colorWeight = smoothstep(0.0, 0.12, chroma);
    float shadow = 1.0 - smoothstep(0.06, 0.48, l);
    float mid = smoothstep(0.05, 0.3, l) * (1.0 - smoothstep(0.55, 1.3, l));
    c = mix(vec3(l), c, 1.18);
    c *= vec3(1.0 + 0.055 * shadow * colorWeight,
              1.0 + 0.025 * mid * colorWeight,
              1.0 + 0.07 * shadow * colorWeight);
    return max(c, vec3(0.0));
}
