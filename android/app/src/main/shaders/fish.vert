#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec4 inNorm;
layout(location = 2) in vec4 inA; // xyz = center, w = radius
layout(location = 3) in vec4 inB; // x = seed, y = speed, z = size, w = schoolSeed

layout(location = 0) out vec3 outWp;
layout(location = 1) out vec3 outN;
layout(location = 2) out vec3 outOp;
layout(location = 3) flat out float outSd;
layout(location = 4) out float outLt;

void main() {
    float s = inB.x;
    vec3 h = vec3(hs(s), hs(s + 0.37), hs(s + 0.71));
    float R = inA.w, t = g.cam.w;
    float ta = t * inB.y + inB.w * 6.3 + (h.x - 0.5) * (26.0 / R);
    float ph = inB.w * 17.0;
    vec3 P = inA.xyz + vec3(R * cos(ta), 2.2 * sin(3.0 * ta + ph), R * 0.6 * sin(ta));
    vec3 T = normalize(vec3(-R * sin(ta), 6.6 * cos(3.0 * ta + ph), R * 0.6 * cos(ta))) * sign(inB.y);
    vec3 S = normalize(cross(vec3(0.0, 1.0, 0.0), T));
    vec3 Up = cross(T, S);
    vec3 off = S * ((h.y - 0.5) * 5.0 + sin(t * 0.6 + s * 40.0) * 0.5) +
               Up * ((h.z - 0.5) * 3.2 + cos(t * 0.5 + s * 31.0) * 0.4);
    vec3 l = inPos * inB.z * (0.75 + 0.5 * h.z);
    l.z += sin(t * 9.0 + s * 50.0 + l.x * 5.0) * 0.22 * (0.25 * inB.z - l.x);
    vec3 w = P + off + T * l.x + Up * l.y + S * l.z;
    gl_Position = g.vp * vec4(w, 1.0);
    outWp = w;
    outN = T * inNorm.x + Up * inNorm.y + S * inNorm.z;
    outOp = inPos;
    outSd = s;
    outLt = shadow1(w);
}
