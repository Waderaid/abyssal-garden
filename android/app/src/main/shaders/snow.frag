#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec2 inUv;
layout(location = 1) flat in vec4 inPr;
layout(location = 2) in vec3 inWp;
layout(location = 0) out vec4 outColor;

void main() {
    float r = length(inUv);
    float m = ss(1.0, 0.2, r);
    float z = zone(inWp);
    vec3 c = (sunE(inWp.y, z) * inPr.y * 0.8 + amb(inWp, vec3(0.0, 1.0, 0.0), 1.0, z) * 0.3) *
             mix(vec3(1.0), vec3(0.7, 1.0, 0.9), inPr.z);
    outColor = vec4(min(max(c * m * m * inPr.x * exp(-SIG.g * inPr.w), vec3(0.0)), vec3(8.0)), 0.0);
}
