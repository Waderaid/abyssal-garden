#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec4 inA;
layout(location = 0) out vec2 outUv;
layout(location = 1) flat out vec4 outPr;
layout(location = 2) out vec3 outWp;

void main() {
    uint vi = uint(gl_VertexIndex);
    vec2 q = vec2(float(vi & 1u), float(vi >> 1u)) * 2.0 - 1.0;
    float t = g.cam.w;
    float B = 44.0;
    vec3 p = inA.xyz * B + vec3(t * 0.22, t * 0.05, t * 0.13) +
             0.5 * vec3(sin(t * 0.3 + inA.x * 60.0), sin(t * 0.23 + inA.y * 50.0), cos(t * 0.27 + inA.z * 70.0));
    p = g.cam.xyz + (fract((p - g.cam.xyz) / B + 0.5) - 0.5) * B;
    float d = length(p - g.cam.xyz);
    float sz = 0.012 + 0.045 * inA.w * inA.w * inA.w;
    vec3 w = p + (g.right.xyz * q.x + g.up.xyz * q.y) * max(sz, d * 0.0011);
    gl_Position = g.vp * vec4(w, 1.0);
    outUv = q;
    outWp = p;
    float fade = ss(B * 0.5, B * 0.32, d) * ss(0.6, 2.5, d) * min(1.0, sz / max(d * 0.0011, 1e-5)) * ss(-0.3, -1.5, p.y);
    float tw = 0.6 + 0.4 * sin(t * (1.0 + inA.w * 2.0) + inA.x * 100.0);
    outPr = vec4(fade * tw, shadow1(p), inA.w, d);
}
