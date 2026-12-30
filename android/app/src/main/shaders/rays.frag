#version 450
#include "common.glsl"

layout(set = 0, binding = 1) uniform sampler sRep;
layout(set = 0, binding = 2) uniform samplerShadow sCmp;
layout(set = 0, binding = 3) uniform texture2D tShadow;
layout(set = 0, binding = 4) uniform texture2D tWater;
layout(set = 0, binding = 5) uniform texture2D tDepth;
layout(set = 0, binding = 6) uniform texture3D tVol;
layout(set = 0, binding = 7) uniform sampler sClamp;

layout(constant_id = 0) const int RAYN = 20;
layout(location = 0) out vec4 outColor;

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy) * 2;
    ivec2 dm = textureSize(sampler2D(tDepth, sClamp), 0) - ivec2(1);
    float dp = texelFetch(sampler2D(tDepth, sClamp), clamp(px, ivec2(0), dm), 0).r;
    vec2 uv = gl_FragCoord.xy * 2.0 * g.res.zw;
    float tanX = mix(g.tanBounds.x, g.tanBounds.y, uv.x);
    float tanY = mix(g.tanBounds.w, g.tanBounds.z, uv.y);
    vec3 rv = g.fwd.xyz + g.right.xyz * tanX + g.up.xyz * tanY;
    float rl = length(rv);
    vec3 rd = rv / max(rl, 1e-5);
    float zl = g.fwd.w / max(dp, 1e-6);
    float tm = min(zl * rl, 120.0);
    if (rd.y > 1e-4) tm = min(tm, -g.cam.y / rd.y);

    vec3 ro = g.cam.xyz, sx = g.sun.xyz, k = kd(g.sun.w), sgz = sg(g.sun.w);
    float dt = tm / float(RAYN);
    float j = ign(gl_FragCoord.xy);
    vec3 acc = vec3(0.0);
    for (int n = 0; n < RAYN; ++n) {
        float t = (float(n) + j) * dt;
        vec3 p = ro + rd * t;
        vec4 s = g.sm * vec4(p, 1.0);
        float vis = textureLod(sampler2DShadow(tShadow, sCmp), vec3(s.x * 0.5 + 0.5, 0.5 - s.y * 0.5, s.z - 0.0006), 0.0);
        vec2 q = p.xz - sx.xz * (p.y / sx.y);
        float pat = ss(0.3, 0.7, textureLod(sampler2D(tWater, sRep), q / 27.0, 2.5).r) *
                    ss(0.15, 0.6, textureLod(sampler2D(tWater, sRep), q.yx / 11.0 + 0.3, 2.0).r);
        float o = textureLod(sampler3D(tVol, sClamp), (p - vec3(-192.0, -56.0, -192.0)) / vec3(384.0, 60.0, 384.0), 0.0).r;
        float mist = sat(1.0 - (o - 0.5) * 3.4);
        acc += exp(-sgz * t + k * (p.y / sx.y)) * (vis * (0.012 + pat * 6.0) * (1.0 + 1.2 * mist * mist));
    }
    float mu = max(dot(rd, sx), 0.0);
    float ph = mix(0.2 + 2.0 * mu * mu * mu, 0.8, g.sun.w);
    vec3 wc = mix(WCOL + vec3(0.04, 0.07, 0.05), PCOL + vec3(0.28, 0.16, 0.12), g.sun.w);
    outColor = vec4(min(acc * dt * sgz * wc * SUNC * ph * g.mis.y * (1.0 - 0.55 * g.sun.w), vec3(20.0)), zl);
}
