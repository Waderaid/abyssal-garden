#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec3 inWp;
layout(location = 1) in vec3 inN;
layout(location = 2) in vec2 inUv;
layout(location = 3) flat in vec3 inCol;
layout(location = 4) flat in vec4 inPr;
layout(location = 5) flat in vec2 inSd;
layout(location = 6) flat in vec3 inSpc;

layout(location = 0) out vec4 outColor;

void main() {
    float dist = length(inWp - g.cam.xyz);
    float ca = caus2(inWp, dist);
    vec3 n = normalize(inN);
    if (!gl_FrontFacing) n = -n;
    vec3 V = normalize(g.cam.xyz - inWp), L = g.sun.xyz;
    float z = zone(inWp);
    vec4 lt = texture(sampler2D(tDetail, sRep), vec2(inUv.x * 0.13 + inSd.x * 3.7, inUv.y * 0.8 + inSd.y * 5.3));
    vec4 vv = vol(inWp + vec3(0.0, 0.8, 0.0));
    vec3 E = sunE(inWp.y, z) * shadow1(inWp + L * 0.3);
    float ndl = dot(n, L);
    vec3 alb = inCol * (0.72 + 0.28 * ss(0.0, 0.25, abs(inUv.x))) * mix(0.5, 1.12, inUv.y) *
               (1.0 - 0.45 * ss(30.0, 8.0, dist) * ss(0.6, 1.0, sin(inUv.y * 40.0 - abs(inUv.x) * 7.0 + inSd.x * 40.0))) *
               (0.58 + 0.42 * ss(0.0, 0.13, abs(inUv.x))) * (0.5 + 1.0 * lt.b) * (0.65 + 0.7 * lt.a);
    float ndv = sat(dot(n, V));
    vec3 ir = 0.5 + 0.5 * cos(TAU * (vec3(0.0, 0.33, 0.67) + ndv * 1.1 + inSd.x * 0.22 + inUv.y * 0.5 + 0.55));
    alb = mix(alb, alb * 0.5 + ir * vec3(0.15, 0.13, 0.30), inPr.z * (1.0 - ndv) * 0.8);
    float tr = (max(-ndl, 0.0) * 0.85 + 0.15) * inPr.y;
    vec3 trc = alb * mix(vec3(1.0), vec3(1.5, 1.4, 0.75), sat(inPr.y) * (1.0 - inPr.z));
    float aov = sat((vv.r - 0.5) * 6.0) * mix(0.4, 1.0, inUv.y);
    vec3 am = (amb(inWp, n, vv.g, z) + amb(inWp, -n, vv.g, z) * inPr.y * 0.55 * vec3(1.1, 1.15, 0.7) +
               side(inWp, n, sat((vv.r - 0.5) * 4.0), z) * 0.6) * (0.3 + 0.7 * aov);
    vec3 c = E * (0.06 + ca * 1.5) * (alb * max(ndl, 0.0) + trc * tr) + alb * am;
    vec3 H = normalize(V + L);
    c += E * (pow(sat(dot(n, H)), 40.0) * (0.45 + ir * inPr.z * 2.0) + pow(sat(dot(n, H)), 9.0) * 0.07) +
         am * ir * inPr.z * pow(1.0 - ndv, 3.0) * 1.5;
    c += E * trc * inPr.y * pow(sat(dot(-V, L)), 3.0) * 1.2;
    c += alb * inPr.w * (0.5 + 3.0 * dot(am + E * 0.3, vec3(0.1, 0.5, 0.5)));
    float tw = pow(0.5 + 0.5 * sin(g.cam.w * (0.5 + inSd.y * 1.4) + inSd.x * 90.0), 5.0);
    float m = ss(0.2, 0.0, abs(inUv.y - (0.35 + 0.45 * inSd.y))) * (1.0 - inUv.x * inUv.x);
    float lit = 0.35 + E.g * 1.2;
    c += inSpc * inPr.x * (0.1 + tw) * m * lit * 0.6;
    outColor = fin(fog(c, inWp, z));
}
