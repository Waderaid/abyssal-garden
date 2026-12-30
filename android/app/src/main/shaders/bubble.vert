#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec4 inA;
layout(location = 1) in vec4 inB;
layout(location = 0) out vec2 outUv;
layout(location = 1) flat out vec4 outPr;
layout(location = 2) out vec3 outWp;

void main() {
    uint vi = uint(gl_VertexIndex);
    vec2 q = vec2(float(vi & 1u), float(vi >> 1u)) * 2.0 - 1.0;
    float t = g.cam.w;
    float life = fract(t * inB.y / inB.z + inB.x);
    float h = life * inB.z;
    vec3 p = inA.xyz + vec3(0.0, h, 0.0);
    float wob = inB.w * (0.3 + h * 0.035);
    p.x += sin(t * 1.7 + inB.x * 50.0 + h * 0.6) * wob + sin(h * 0.13 + inB.x * 9.0) * inB.w * 2.0;
    p.z += cos(t * 1.3 + inB.x * 33.0 + h * 0.5) * wob + cos(h * 0.11 + inB.x * 7.0) * inB.w * 2.0;
    float sz = inA.w * (0.55 + 0.7 * life) * ss(0.0, 0.03, life) * ss(0.0, -1.2, p.y);
    vec3 w = p + (g.right.xyz * q.x + g.up.xyz * q.y) * sz;
    gl_Position = g.vp * vec4(w, 1.0);
    outUv = q;
    outWp = p;
    outPr = vec4(inB.x, sz, shadow1(p), 0.0);
}
