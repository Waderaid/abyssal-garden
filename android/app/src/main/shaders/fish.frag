#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec3 inWp;
layout(location = 1) in vec3 inN;
layout(location = 2) in vec3 inOp;
layout(location = 3) flat in float inSd;
layout(location = 4) in float inLt;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 n = normalize(inN), L = g.sun.xyz, V = normalize(g.cam.xyz - inWp);
    float z = zone(inWp);
    vec4 vv = vol(inWp);
    vec3 alb = mix(vec3(0.50, 0.68, 0.80), vec3(0.10, 0.22, 0.40), ss(-0.05, 0.2, inOp.y));
    alb = mix(alb, vec3(0.95, 0.8, 0.3), step(0.86, fract(inSd * 7.7)) * 0.6);
    vec3 E = sunE(inWp.y, z) * inLt;
    vec3 c = alb * (E * (0.25 + 0.75 * sat(dot(n, L))) + amb(inWp, n, vv.g, z) * 1.3);
    c += E * pow(sat(dot(n, normalize(V + L))), 24.0) * 1.6 + vec3(0.3, 0.6, 0.7) * pow(1.0 - sat(dot(n, V)), 3.0) * 0.25 * vv.g;
    outColor = fin(fog(c, inWp, z));
}
