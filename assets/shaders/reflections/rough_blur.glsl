vec2 depthUV(vec2 uv) {
    return PARAMS.w > 0.5 ? vec2(uv.x, 1.0 - uv.y) : uv;
}

void main() {
    vec4 center = texture(REFLECTION, v_texcoord);
    if (center.a < 0.004) {
        frag_color = vec4(0.0);
        return;
    }

    vec4 surface = texture(SURFACE, depthUV(v_texcoord));
    float radius = PARAMS.z * surface.b;
    if (radius < 0.25) {
        // The render target blend applies coverage, including this sharp path.
        frag_color = vec4(center.rgb / center.a, center.a);
        return;
    }

    vec3 color = center.rgb;
    float coverage = center.a;
    const int taps = 12;
    for (int i = 0; i < taps; ++i) {
        float angle = float(i) * 2.39996323;
        float scale = sqrt((float(i) + 0.5) / float(taps));
        vec2 sampleUV = v_texcoord + vec2(cos(angle), sin(angle)) * (scale * radius) * PARAMS.xy;
        vec4 other = texture(SURFACE, depthUV(sampleUV));
        if (length(other.rg - surface.rg) > 0.07 || abs(other.b - surface.b) > 0.10 ||
            abs(other.a - surface.a) > 0.15) continue;
        vec4 reflection = texture(REFLECTION, sampleUV);
        float weight = exp(-2.0 * scale * scale);
        color += reflection.rgb * weight;
        coverage += reflection.a * weight;
    }
    frag_color = vec4(color / max(coverage, 0.004), center.a);
}
