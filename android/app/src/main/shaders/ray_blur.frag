#version 450
layout(set = 0, binding = 0) uniform texture2D tR;
layout(set = 0, binding = 1) uniform sampler sClamp;
layout(location = 0) out vec4 outColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 mx = textureSize(sampler2D(tR, sClamp), 0) - ivec2(1);
    vec4 c = texelFetch(sampler2D(tR, sClamp), clamp(p, ivec2(0), mx), 0);
    vec3 acc = vec3(0.0);
    float ws = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec4 r = texelFetch(sampler2D(tR, sClamp), clamp(p + ivec2(x, y), ivec2(0), mx), 0);
            float w = 1.0 / (0.03 + abs(r.a - c.a) / max(c.a, 1e-4));
            acc += r.rgb * w;
            ws += w;
        }
    }
    outColor = vec4(acc / max(ws, 1e-5), c.a);
}
