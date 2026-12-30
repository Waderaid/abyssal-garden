#version 450
#include "scene_bindings.glsl"
layout(location = 0) in vec3 inWp;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 p = g.cam.xyz + normalize(inWp - g.cam.xyz) * 240.0;
    outColor = fin(fog(vec3(0.0), p, zone(p)));
}
