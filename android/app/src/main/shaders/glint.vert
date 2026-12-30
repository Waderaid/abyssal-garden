#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec4 inA;
layout(location = 1) in vec4 inB;
layout(location = 0) out vec2 outUv;
layout(location = 1) flat out vec3 outCol;

vec2 sway(vec2 p, float h, float t) {
    float ph = dot(p, vec2(0.031, 0.017));
    float a = 0.024 * pow(max(h, 0.0), 1.25);
    return a * (vec2(sin(t * 0.5 + ph + h * 0.09), cos(t * 0.37 + ph * 1.3 + h * 0.07)) +
                0.35 * vec2(sin(t * 1.3 + ph * 3.0 + h * 0.3), cos(t * 1.1 + ph * 2.0 + h * 0.23)));
}

vec3 pal(float h) {
    if (h < 0.3) return vec3(1.0, 0.62, 0.08);
    if (h < 0.6) return vec3(0.12, 1.0, 0.22);
    if (h < 0.8) return vec3(0.2, 0.85, 1.0);
    return vec3(1.0, 0.3, 0.8);
}

void main() {
    uint vi = uint(gl_VertexIndex);
    vec2 q = vec2(float(vi & 1u), float(vi >> 1u)) * 2.0 - 1.0;
    float t = g.cam.w;
    vec3 p = inA.xyz;
    vec2 sw = sway(inA.xz, inA.w, t);
    p.x += sw.x; p.z += sw.y;
    p += 0.1 * vec3(sin(t * 0.7 + inB.x * 50.0), sin(t * 0.9 + inB.x * 70.0), cos(t * 0.8 + inB.x * 90.0));
    float d = length(p - g.cam.xyz);
    if (d > 120.0 || dot(p - g.cam.xyz, g.fwd.xyz) < -1.0) {
        gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
        outUv = q; outCol = vec3(0.0);
        return;
    }
    float tw = pow(0.5 + 0.5 * sin(t * (0.35 + 0.9 * hs(inB.x)) + inB.x * 100.0), 4.0);
    float sz = min(max(inB.z, d * 0.0026), d * 0.0045);
    vec3 w = p + (g.right.xyz * q.x + g.up.xyz * q.y) * sz;
    gl_Position = g.vp * vec4(w, 1.0);
    outUv = q;
    float z = zone(p);
    float lit = 0.3 + 1.8 * shadow1(p) * sunE(p.y, z).g;
    float e = inB.z / max(sz, 1e-5);
    outCol = pal(inB.y) * (0.12 + tw * 1.7) * lit * e * e * exp(-SIG.g * d) * ss(0.4, 1.5, d) * 17.0;
}
