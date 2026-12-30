#ifndef ABYSSAL_SCENE_BINDINGS_GLSL
#define ABYSSAL_SCENE_BINDINGS_GLSL

#include "common.glsl"

layout(set = 0, binding = 1) uniform sampler sRep;
layout(set = 0, binding = 2) uniform sampler sClamp;
layout(set = 0, binding = 3) uniform samplerShadow sCmp;
layout(set = 0, binding = 4) uniform texture2D tShadow;
layout(set = 0, binding = 5) uniform texture2D tWater;
layout(set = 0, binding = 6) uniform texture2D tDetail;
layout(set = 0, binding = 7) uniform texture3D tVol;
layout(set = 0, binding = 8) uniform texture2D tMap;

layout(constant_id = 10) const float SHADOW_RES = 2048.0;
layout(constant_id = 11) const int LOW_QUALITY = 0;

vec3 shUV(vec3 p) {
    vec4 s = g.sm * vec4(p, 1.0);
    return vec3(s.x * 0.5 + 0.5, 0.5 - s.y * 0.5, s.z - 0.0007);
}

float shadow1(vec3 p) {
    vec3 s = shUV(p);
    return textureLod(sampler2DShadow(tShadow, sCmp), s, 0.0);
}

float shadow4(vec3 p) {
    vec3 s = shUV(p);
    float e = 1.8 / SHADOW_RES;
    return (textureLod(sampler2DShadow(tShadow, sCmp), s + vec3(-e, -e, 0.0), 0.0) +
            textureLod(sampler2DShadow(tShadow, sCmp), s + vec3( e, -e, 0.0), 0.0) +
            textureLod(sampler2DShadow(tShadow, sCmp), s + vec3(-e,  e, 0.0), 0.0) +
            textureLod(sampler2DShadow(tShadow, sCmp), s + vec3( e,  e, 0.0), 0.0)) * 0.25;
}

float shadow9(vec3 p) {
    if (LOW_QUALITY != 0) return shadow1(p);
    vec3 s = shUV(p);
    float e = 2.1 / SHADOW_RES;
    float a = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            a += textureLod(sampler2DShadow(tShadow, sCmp), s + vec3(vec2(float(x), float(y)) * e, 0.0), 0.0);
        }
    }
    return a / 9.0;
}

vec2 cuv(vec3 p) { return p.xz - g.sun.xz * (p.y / g.sun.y); }

vec3 caus(vec3 p, float d) {
    vec2 q = cuv(p);
    vec2 o = vec2(0.004, 0.0025);
    vec3 a = vec3(
        texture(sampler2D(tWater, sRep), q / 3.3 + o).r,
        texture(sampler2D(tWater, sRep), q / 3.3).r,
        texture(sampler2D(tWater, sRep), q / 3.3 - o).r
    );
    float b = texture(sampler2D(tWater, sRep), q.yx / 6.9 + 0.37).r;
    vec3 c = min(pow(max(a, vec3(0.0)), vec3(2.3)) * 5.0 * (0.45 + b * 1.3), vec3(4.0));
    return mix(c, vec3(0.33), ss(35.0, 100.0, d));
}

float caus2(vec3 p, float d) {
    vec2 q = cuv(p);
    float c = min(pow(max(texture(sampler2D(tWater, sRep), q / 4.1).r, 0.0), 1.4) * 2.6 *
                  (0.45 + texture(sampler2D(tWater, sRep), q.yx / 6.9 + 0.37).r * 1.3), 2.6);
    return mix(c, 0.33, ss(35.0, 100.0, d));
}

vec3 sunE(float y, float z) {
    return SUNC * exp(kd(z) * (min(y, 0.0) / g.sun.y)) * (0.5 + 0.5 * sat(-y / 30.0));
}

vec4 vol(vec3 p) {
    return textureLod(sampler3D(tVol, sClamp), (p - vec3(-192.0, -56.0, -192.0)) / vec3(384.0, 60.0, 384.0), 0.0);
}

vec3 amb(vec3 p, vec3 n, float sky, float z) {
    float up = n.y * 0.5 + 0.5;
    return mix(vec3(0.22, 0.60, 0.80), vec3(0.34, 0.56, 0.82), z) *
           exp(kd(z) * min(p.y, 0.0) * 1.2) * (0.3 + 0.7 * sky) *
           (0.24 + 0.76 * up * up) * 1.3 * (0.55 + 0.45 * sat(-p.y / 30.0)) +
           vec3(0.003, 0.010, 0.016);
}

float zone(vec3 p) {
    return mix(g.sun.w, textureLod(sampler2D(tMap, sClamp), p.xz / 384.0 + 0.5, 0.0).b, 0.2);
}

vec3 side(vec3 p, vec3 n, float open, float z) {
    return mix(WCOL, PCOL, z) * exp(kd(z) * min(p.y, 0.0)) * open * (1.0 - abs(n.y)) * 0.7;
}

vec3 fog(vec3 c, vec3 wp, float z) {
    vec3 v = wp - g.cam.xyz;
    float d = length(v);
    vec3 rd = v / max(d, 1e-5);
    return c * exp(-sg(z) * d) * ss(230.0, 185.0, d) +
           fogIn(g.cam.xyz, rd, d, z, g.sun.xyz) * (0.58 + 0.42 * vol(g.cam.xyz + rd * min(d, 150.0)).g);
}

#endif
