// Experimental surface colour hook. No light-array size or GPU slots in author code.
vec3 nc_surface_color_v0(vec3 linear_color, vec3 world_position) {
    float band = smoothstep(0.35, 0.65, fract(world_position.y * 2.0));
    return linear_color * mix(vec3(0.55, 0.75, 1.0), vec3(1.0, 0.9, 0.6), band);
}
