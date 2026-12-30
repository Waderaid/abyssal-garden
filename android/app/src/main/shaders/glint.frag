#version 450
layout(location = 0) in vec2 inUv;
layout(location = 1) flat in vec3 inCol;
layout(location = 0) out vec4 outColor;

float ss(float a, float b, float x) { float t = clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }

void main() {
    float r = dot(inUv, inUv);
    outColor = vec4(min(inCol * exp(-r * 7.0) * (1.0 - ss(0.7, 1.0, r)), vec3(10.0)), 0.0);
}
