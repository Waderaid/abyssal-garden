#version 450
layout(push_constant) uniform LaserPC {
    mat4 vp;
    vec4 p0; // start
    vec4 p1; // end
    vec4 col;
} pc;
layout(location = 0) out float outT;
void main() {
    float t = float(gl_VertexIndex & 1u);
    outT = t;
    vec3 w = mix(pc.p0.xyz, pc.p1.xyz, t);
    gl_Position = pc.vp * vec4(w, 1.0);
}
