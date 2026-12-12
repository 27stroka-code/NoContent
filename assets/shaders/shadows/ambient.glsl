// Low-order diffuse sky/ground fill for the legacy ambient light.
float ncAmbientWeight(vec3 normal, vec3 sunDirection, float sunWeight) {
    // With no directional source, dim the underside without introducing a
    // horizontal direction in rooms. Daylight gives the fill a broad sunward lobe.
    float skyWeight = 0.95 + (0.12 + 0.12 * sunWeight) * normal.y;
    float horizonWeight = dot(normal.xz, -sunDirection.xz);
    return skyWeight + 0.34 * sunWeight * horizonWeight;
}
