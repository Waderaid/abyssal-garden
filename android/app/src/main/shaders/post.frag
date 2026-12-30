#version 450
#include "common.glsl"

layout(set = 0, binding = 1) uniform sampler sClamp;
layout(set = 0, binding = 2) uniform texture2D tS;
layout(set = 0, binding = 3) uniform texture2D tR;
layout(set = 0, binding = 4) uniform texture2D tB;
layout(set = 0, binding = 5) uniform texture2D tDp;
layout(location = 0) out vec4 outColor;

vec3 tmap(vec3 x) { return sat3((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14)); }

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    ivec2 smx = textureSize(sampler2D(tS, sClamp), 0) - ivec2(1);
    ivec2 spx = clamp(px, ivec2(0), smx);
    vec2 uv = gl_FragCoord.xy * g.res.zw;
    float zf = g.fwd.w / max(texelFetch(sampler2D(tDp, sClamp), spx, 0).r, 1e-6);

    vec2 h = gl_FragCoord.xy * 0.5 - 0.5;
    vec2 b = floor(h);
    vec2 f = h - b;
    ivec2 bi = ivec2(b);
    ivec2 mx = textureSize(sampler2D(tR, sClamp), 0) - ivec2(1);
    vec3 acc = vec3(0.0);
    float ws = 0.0;
    for (int k = 0; k < 4; ++k) {
        ivec2 o = ivec2(k & 1, k >> 1);
        vec4 r = texelFetch(sampler2D(tR, sClamp), clamp(bi + o, ivec2(0), mx), 0);
        float bw = mix(1.0 - f.x, f.x, float(o.x)) * mix(1.0 - f.y, f.y, float(o.y));
        float w = (bw + 0.02) / (0.02 + abs(r.a - zf) / max(zf, 1e-4));
        acc += r.rgb * w;
        ws += w;
    }

    vec3 c = texelFetch(sampler2D(tS, sClamp), spx, 0).rgb + acc / max(ws, 1e-5);
    vec3 bl = textureLod(sampler2D(tB, sClamp), uv, 0.0).rgb;
    c = mix(c, bl, 0.06) + bl * 0.03;
    c *= g.mis.x;
    vec2 q = uv - 0.5;
    c *= 1.0 - dot(q, q) * 0.55;
    c = tmap(c);
    float l0 = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float l = mix(l0, l0 * l0 * (3.0 - 2.0 * l0), 0.55);
    c *= l / max(l0, 1e-4);
    c = mix(c, vec3(l), ss(0.55, 1.0, l) * 0.1);
    c = mix(vec3(l), c, 0.93) + vec3(0.008, 0.002, 0.0);
    // Avoid double-gamma when writing into a hardware VK_FORMAT_*_SRGB OpenXR swapchain!
    if (g.mis.w < 0.5) {
        c = pow(max(c, vec3(0.0)), vec3(1.0 / 2.2));
    }
    float n = ign(gl_FragCoord.xy) + ign(gl_FragCoord.xy + 37.0) - 1.0;
    outColor = vec4(clamp(c + n / 255.0, 0.0, 1.0), 1.0);
}
