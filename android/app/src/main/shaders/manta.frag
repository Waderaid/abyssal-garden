#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec3 inWp;
layout(location = 1) in vec3 inN;
layout(location = 2) in vec3 inOp;
layout(location = 3) flat in float inSd;
layout(location = 0) out vec4 outColor;

void main() {
    float dist = length(inWp - g.cam.xyz);
    vec3 ca = caus(inWp, dist);
    vec4 tx = texture(sampler2D(tDetail, sRep), inOp.xz * 0.9 + inSd);
    vec3 n = normalize(inN + (vec3(tx.r, 0.0, tx.g) - vec3(0.5, 0.0, 0.5)) * 0.5);
    vec3 L = g.sun.xyz, V = normalize(g.cam.xyz - inWp);
    float z = zone(inWp);
    vec4 vv = vol(inWp);
    float top = ss(-0.2, 0.25, normalize(inN).y);
    float au = abs(inOp.x);
    float gill = ss(0.25, 0.0, abs(au - 0.13) * 8.0) * ss(0.04, 0.12, inOp.z) * ss(0.34, 0.26, inOp.z) * ss(0.2, 0.8, sin(inOp.z * 110.0));
    vec3 belly = vec3(0.13, 0.17, 0.21) * (0.6 + 0.6 * tx.b) * (1.0 - 0.7 * gill);
    belly = mix(belly, vec3(0.05, 0.08, 0.11), sat(ss(0.45, 0.9, au + tx.a * 0.35) + ss(-0.1, -0.4, inOp.z + tx.b * 0.2) * 0.7));
    vec3 back = vec3(0.04, 0.065, 0.10) + vec3(0.10, 0.16, 0.2) * ss(0.5, 0.75, tx.a);
    back = mix(back, vec3(0.36, 0.46, 0.52), ss(0.25, 0.0, abs(au - 0.26) * 3.5 + abs(inOp.z - 0.12) * 5.0) * 0.8);
    vec3 alb = mix(belly, back, top);
    vec3 E = sunE(inWp.y, z) * shadow4(inWp + n * 0.3);
    float ndv = sat(dot(n, V));
    vec3 ir = 0.5 + 0.5 * cos(TAU * (vec3(0.0, 0.33, 0.67) + ndv * 1.1 + tx.a * 1.5 + 0.55));
    vec3 fillN = vec3(n.x, abs(n.y) * 0.55 + 0.25, n.z);
    vec3 c = alb * (E * sat(dot(n, L)) * (0.3 + ca) + amb(inWp, fillN, vv.g, z) * 1.1 + side(inWp, n, 1.0, z) * 0.8);
    c += ir * vec3(0.35, 0.16, 0.6) * (0.07 + 0.22 * tx.b) * (0.4 + E.g * 0.2 * ca.g) * (1.0 - top * 0.3);
    c += E * pow(sat(dot(n, normalize(V + L))), 30.0) * 0.5 * (0.3 + ca);
    vec3 sky = amb(inWp, vec3(0.0, 1.0, 0.0), vv.g, z);
    c += alb * sky * ca * 0.45 * (1.0 - top) + sky * pow(1.0 - ndv, 3.0) * 0.35;
    outColor = fin(fog(c, inWp, z));
}
