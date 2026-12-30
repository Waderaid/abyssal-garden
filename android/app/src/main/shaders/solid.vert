#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec4 inNorm; // snorm8x4 normal + aux
layout(location = 2) in vec4 inA;    // xyz = pos, w = scale
layout(location = 3) in vec4 inB;    // quat
layout(location = 4) in vec4 inC;    // x = mat, y = seed, z = ts, w = bob

layout(location = 0) out vec3 outWp;
layout(location = 1) out vec3 outN;
layout(location = 2) out vec3 outOp;
layout(location = 3) out vec3 outOn;
layout(location = 4) flat out vec4 outM;
layout(location = 5) flat out vec4 outQ;
layout(location = 6) out float outAo;

void main() {
    float sc = inA.w;
    if (inC.x < 1.5 && inC.z > 1.5 && g.res.x > 0.0) {
        sc *= 1.0 - ss(inC.z * 0.7, inC.z, distance(inA.xyz, g.cam.xyz) / g.mis.z);
    }
    vec3 w = inA.xyz + qrot(inB, inPos * sc);
    w.y += sin(g.cam.w * 0.3 + inC.y * 40.0) * inC.w;
    gl_Position = g.vp * vec4(w, 1.0);
    outWp = w;
    outN = qrot(inB, inNorm.xyz);
    outOp = inPos * inA.w + inC.y * 37.0;
    outOn = inNorm.xyz;
    outM = inC;
    outQ = inB;
    outAo = inNorm.w;
}
