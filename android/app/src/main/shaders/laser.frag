#version 450
layout(push_constant) uniform LaserPC {
    mat4 vp;
    vec4 p0;
    vec4 p1;
    vec4 col;
} pc;
layout(location = 0) in float inT;
layout(location = 0) out vec4 outColor;
void main() {
    float a = pc.col.a * (1.0 - inT * 0.45);
    outColor = vec4(pc.col.rgb * a, a);
}
