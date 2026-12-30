#version 450
void main() {
    uint i = uint(gl_VertexIndex);
    gl_Position = vec4(float(int(i & 1u) * 4 - 1), float(int(i >> 1u) * 4 - 1), 0.0, 1.0);
}
