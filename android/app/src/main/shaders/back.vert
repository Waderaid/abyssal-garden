#version 450
#include "scene_bindings.glsl"
layout(location = 0) out vec3 outWp;

void main() {
    uint i = uint(gl_VertexIndex);
    vec2 p = vec2(float(i & 1u), float(i >> 1u)) * 2.0 - 1.0;
    float tanX = mix(g.tanBounds.x, g.tanBounds.y, p.x * 0.5 + 0.5);
    float tanY = mix(g.tanBounds.z, g.tanBounds.w, p.y * 0.5 + 0.5);
    outWp = g.cam.xyz + g.fwd.xyz + g.right.xyz * tanX + g.up.xyz * tanY;
    gl_Position = vec4(p, 1e-7, 1.0);
}
