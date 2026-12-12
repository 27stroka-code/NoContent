// Color API v0: RGB transfer only. Alpha, normals and data textures stay linear.
vec3 nc_srgb_decode(vec3 value){
    vec3 a=abs(value);
    return sign(value)*mix(a/12.92,pow((a+.055)/1.055,vec3(2.4)),greaterThan(a,vec3(.04045)));
}
vec3 nc_srgb_encode(vec3 value){
    vec3 a=abs(value);
    return sign(value)*mix(12.92*a,1.055*pow(a,vec3(1./2.4))-.055,greaterThan(a,vec3(.0031308)));
}
