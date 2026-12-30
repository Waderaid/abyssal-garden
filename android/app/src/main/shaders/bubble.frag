#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec2 inUv;
layout(location = 1) flat in vec4 inPr;
layout(location = 2) in vec3 inWp;
layout(location = 0) out vec4 outColor;

void main() {
    float t = g.cam.w;
    float an = atan(inUv.y, inUv.x + 1e-4);
    float big = ss(0.04, 0.22, inPr.y);
    float r = length(inUv) / (0.9 + big * 0.05 * sin(an * 3.0 + t * 5.0 + inPr.x * 40.0) + big * 0.02 * sin(an * 5.0 - t * 7.0));
    float aa = fwidth(r) * 1.5;
    float disc = 1.0 - ss(1.0 - aa, 1.0, r);
    float rim = ss(0.55, 0.98, r);
    float hl = ss(0.34, 0.0, length(inUv - vec2(-0.36, 0.42))) + 0.5 * ss(0.2, 0.0, length(inUv - vec2(0.4, -0.42)));
    float z = zone(inWp);
    vec3 E = sunE(inWp.y, z) * (0.25 + 0.75 * inPr.z);
    vec3 hi = fogIn(inWp, vec3(0.0, 1.0, 0.0), 80.0, z, g.sun.xyz) * 1.5;
    vec3 lo = fogIn(inWp, vec3(0.0, -1.0, 0.0), 80.0, z, g.sun.xyz);
    vec3 c = mix(lo, hi, ss(-0.5, 0.8, inUv.y + rim * 0.4)) * (0.5 + 1.2 * rim) + E * hl * 1.6;
    float al = disc * sat(0.03 + rim * rim * rim * 0.9 + hl);
    vec3 v = inWp - g.cam.xyz;
    float d = length(v);
    float T = exp(-SIG.g * d) * ss(1.2, 3.0, d);
    c = c * T + fogIn(g.cam.xyz, v / max(d, 1e-5), d, z, g.sun.xyz) * (1.0 - T);
    al *= mix(0.35, 1.0, T);
    outColor = vec4(min(max(c * al, vec3(0.0)), vec3(20.0)), al);
}
