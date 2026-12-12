// PineShaders display curve and vibrance, with the supplied pack's defaults.
// Input is scene-linear RGB and output uses the pack's 2.2 display gamma.
vec3 pineGrade(vec3 linearColor) {
    vec3 exposed = max(linearColor, vec3(0.0)) * 0.95;
    vec3 shoulder = exposed * inversesqrt(1.0 + exposed * exposed);
    vec3 rgb = pow(shoulder, mix(vec3(1.10), vec3(1.30), sqrt(shoulder)) / 2.2);

    float low = min(rgb.r, min(rgb.g, rgb.b));
    float high = max(rgb.r, max(rgb.g, rgb.b));
    float mean = (rgb.r + rgb.g + rgb.b) / 3.0;
    float response = (1.0 - (high - low)) * (1.0 - high) * mean * 5.0;
    float vibrance = 1.85;
    vec3 midpoint = vec3((low + high) * 0.5);

    // Saturation is exactly 1.0 in the reference preset.
    rgb = mix(rgb, mix(rgb, midpoint, 1.0 - vibrance), response);
    return mix(rgb, midpoint, (1.0 - midpoint) * (2.0 - vibrance) / 2.0 * abs(vibrance - 1.0));
}

// Source is display-encoded here. Resolve world edges before glass and UI.
float edgeValue(vec2 uv, vec3 axis) {
    return dot(textureLod(SOURCE, uv, 0.).rgb, axis);
}

vec3 smoothEdges(vec2 uv, vec3 color) {
    vec2 pixel = 1. / vec2(textureSize(SOURCE, 0));
    vec2 x = vec2(pixel.x, 0.), y = vec2(0., pixel.y);
    vec3 west = textureLod(SOURCE,uv-x,0.).rgb;
    vec3 east = textureLod(SOURCE,uv+x,0.).rgb;
    vec3 north = textureLod(SOURCE,uv-y,0.).rgb;
    vec3 south = textureLod(SOURCE,uv+y,0.).rgb;
    // Equal-luminance boundaries can still have strong colour contrast.
    vec3 range = max(color,max(max(west,east),max(north,south))) -
                 min(color,min(min(west,east),min(north,south)));
    float contrast = max(range.r,max(range.g,range.b));
    if (contrast < max(.024, max(color.r,max(color.g,color.b))*.075)) return color;
    vec3 axis = contrast == range.g ? vec3(0,1,0) :
                contrast == range.r ? vec3(1,0,0) : vec3(0,0,1);
    float c = dot(color,axis);
    float l = dot(west,axis), r = dot(east,axis);
    float u = dot(north,axis), d = dot(south,axis);
    float ul = edgeValue(uv-x-y,axis), ur = edgeValue(uv+x-y,axis);
    float dl = edgeValue(uv-x+y,axis), dr = edgeValue(uv+x+y,axis);
    float horizontal = abs(ul+dl-2.*l) + 2.*abs(u+d-2.*c) + abs(ur+dr-2.*r);
    float vertical = abs(ul+ur-2.*u) + 2.*abs(l+r-2.*c) + abs(dl+dr-2.*d);
    bool alongX = horizontal >= vertical;
    vec2 along = alongX ? x : y;
    vec2 across = alongX ? y : x;
    float a = alongX ? u : l, b = alongX ? d : r;
    bool negative = abs(a-c) > abs(b-c);
    if (negative) {
        across = -across;
        b = a;
    }

    // Follow the boundary to the nearest step in either direction.
    float midpoint = .5*(c+b);
    float threshold = .25*abs(c-b);
    // Some render targets use nearest sampling. Average both texel centres explicitly.
    vec2 boundary = uv + across;
    float left = 0., right = 0., leftDelta = 0., rightDelta = 0.;
    const float steps[8] = float[8](1.,2.,3.,4.,6.,8.,12.,16.);
    for (int i=0; i<8; ++i) {
        if (abs(leftDelta) < threshold) {
            left = steps[i];
            leftDelta = .5*(edgeValue(uv - left*along,axis) + edgeValue(boundary - left*along,axis)) - midpoint;
        }
        if (abs(rightDelta) < threshold) {
            right = steps[i];
            rightDelta = .5*(edgeValue(uv + right*along,axis) + edgeValue(boundary + right*along,axis)) - midpoint;
        }
        if (min(abs(leftDelta),abs(rightDelta)) >= threshold) break;
    }
    left = max(.5,left-.5);
    right = max(.5,right-.5);
    float delta = left < right ? leftDelta : rightDelta;
    float shift = (delta*(c-midpoint) < 0.) ? .5-min(left,right)/max(1.,left+right) : 0.;
    // Limit filtering on narrow lines and acute corners.
    float mean = (2.*(u+d+l+r)+ul+ur+dl+dr)/12.;
    float subpixel = smoothstep(.08,.85,abs(mean-c)/contrast);
    shift = max(shift,.27*subpixel*subpixel);
    vec3 neighbour = alongX ? (negative ? north : south) : (negative ? west : east);
    return mix(color,neighbour,shift);
}

// Four source texels cover an output pixel at 3:2 or 2:1. Weight by overlap
// so alternating 3:2 phases preserve the same brightness on thin edges.
vec4 resolveScene(vec2 uv) {
    vec2 size = vec2(textureSize(SOURCE, 0));
    vec2 footprint = fwidth(uv) * size;
    if (min(footprint.x, footprint.y) < 1.25) {
        vec4 source = textureLod(SOURCE, uv, 0.);
        source.rgb = smoothEdges(uv, source.rgb);
        return source;
    }
    vec2 center = uv * size;
    ivec2 base = ivec2(floor(center - .5));
    vec2 weight = .5 + (center - vec2(base + 1)) / footprint;
    vec4 top = mix(texelFetch(SOURCE, base, 0),
                   texelFetch(SOURCE, base + ivec2(1, 0), 0), weight.x);
    vec4 bottom = mix(texelFetch(SOURCE, base + ivec2(0, 1), 0),
                      texelFetch(SOURCE, base + ivec2(1, 1), 0), weight.x);
    return mix(top, bottom, weight.y);
}

void main() {
    vec4 source = resolveScene(v_texcoord);
    vec3 linearColor = pow(max(source.rgb, vec3(0.0)), vec3(2.2));
    frag_color = vec4(clamp(pineGrade(linearColor), vec3(0), vec3(1)), source.a);
}
