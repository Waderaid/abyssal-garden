#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec4 inNorm;
layout(location = 2) in vec4 inA;
layout(location = 3) in vec4 inB;
layout(location = 0) out vec3 outWp;
layout(location = 1) out vec3 outN;
layout(location = 2) out vec3 outOp;
layout(location = 3) flat out float outSd;

void main() {
    float t = g.cam.w, R = inA.w, sz = inB.z;
    float ta = t * inB.y + inB.x;
    vec3 P = inA.xyz + vec3(R * cos(ta), 2.5 * sin(2.0 * ta + inB.w), R * 0.75 * sin(ta));
    vec3 T = normalize(vec3(-R * sin(ta), 5.0 * cos(2.0 * ta + inB.w), R * 0.75 * cos(ta))) * sign(inB.y);
    vec3 S = normalize(cross(vec3(0.0, 1.0, 0.0), T));
    vec3 Up = cross(T, S);
    float bank = -0.28 * sign(inB.y);
    vec3 S2 = S * cos(bank) + Up * sin(bank);
    Up = Up * cos(bank) - S * sin(bank);
    S = S2;
    float u = inNorm.w, au = abs(u);
    float fp = t * 1.25 + inB.w * 5.0 - au * 1.2;
    float amp = 0.36 * pow(au, 1.6);
    vec3 l = inPos;
    l.y += amp * sin(fp) - 0.1 * sin(t * 1.25 + inB.w * 5.0);
    float tail = ss(-0.5, -1.9, l.z) * step(au, 0.001);
    l.x += tail * sin(t * 0.8 + l.z * 2.0) * 0.12;
    float sgnU = u < 0.0 ? -1.0 : (u > 0.0 ? 1.0 : 0.0);
    float sl = (0.576 * pow(max(au, 1e-5), 0.6) * sin(fp) - 0.43 * pow(au, 1.6) * cos(fp)) * sgnU;
    vec3 ln = normalize(vec3(inNorm.x - sl * inNorm.y, inNorm.y + sl * inNorm.x, inNorm.z));
    vec3 w = P + (S * l.x + Up * l.y + T * l.z) * sz;
    gl_Position = g.vp * vec4(w, 1.0);
    outWp = w;
    outN = S * ln.x + Up * ln.y + T * ln.z;
    outOp = inPos;
    outSd = inB.w;
}
