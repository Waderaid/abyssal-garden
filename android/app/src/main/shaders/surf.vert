#version 450
#include "scene_bindings.glsl"
layout(location = 0) out vec3 outWp;

void main() {
    uint i = uint(gl_VertexIndex);
    vec2 p = vec2(float(i & 1u), float(i >> 1u)) * 2.0 - 1.0;
    vec3 wp = vec3(g.cam.x + p.x * 900.0, 0.0, g.cam.z + p.y * 900.0);
    outWp = wp;
    gl_Position = g.vp * vec4(wp, 1.0);
}
