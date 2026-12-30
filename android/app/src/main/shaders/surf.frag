#version 450
#include "scene_bindings.glsl"
layout(location = 0) in vec3 inWp;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 v = inWp - g.cam.xyz;
    float d = length(v);
    vec3 V = v / max(d, 1e-5);
    float fl = ss(260.0, 60.0, d);
    vec2 s = (texture(sampler2D(tWater, sRep), inWp.xz / 13.0).ba +
              texture(sampler2D(tWater, sRep), inWp.zx / 4.7 + 0.2).ba * 0.7 +
              texture(sampler2D(tWater, sRep), inWp.xz / 37.0 + 0.6).ba * 0.8) * fl;
    vec3 n = normalize(vec3(-s.x * 0.8, -1.0, -s.y * 0.8));
    float ci = sat(dot(V, -n));
    float k = 1.0 - 1.769 * (1.0 - ci * ci);
    float win = ss(0.0, 0.22, k);
    vec3 rr = refract(V, n, 1.33);
    float sd = max(dot(rr, g.sun.xyz), 0.0);
    float fr = pow(1.0 - sqrt(max(k, 0.0)), 5.0);
    vec3 sky = (vec3(0.30, 0.78, 1.0) * 1.3 * clamp(1.0 + 3.8 * (s.x * 0.6 - s.y * 0.8), 0.25, 3.0) +
                vec3(1.0, 0.95, 0.85) * (pow(sd, 60.0) * 1.3 + pow(sd, 500.0) * 12.0)) * (1.0 - fr);
    float z = zone(inWp);
    vec3 R = reflect(V, n);
    vec3 refl = fogIn(inWp, R, 300.0, z, g.sun.xyz) * 1.15;
    outColor = fin(fog(mix(refl, sky, win), inWp, z));
}
