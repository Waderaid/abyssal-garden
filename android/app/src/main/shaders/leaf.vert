#version 450
#include "scene_bindings.glsl"

layout(constant_id = 0) const float ROWS = 7.0;
layout(constant_id = 1) const float FAR = 150.0;

layout(location = 0) in vec4 inA; // xyz = base pos, w = length
layout(location = 1) in vec4 inB; // x = yaw, y = tilt, z = width, w = height above floor
layout(location = 2) in vec4 inC; // x = type/255, y = s1, z = s2, w = bend

layout(location = 0) out vec3 outWp;
layout(location = 1) out vec3 outN;
layout(location = 2) out vec2 outUv;
layout(location = 3) flat out vec3 outCol;
layout(location = 4) flat out vec4 outPr;
layout(location = 5) flat out vec2 outSd;
layout(location = 6) flat out vec3 outSpc;

vec2 sway(vec2 p, float h, float t) {
    float ph = dot(p, vec2(0.031, 0.017));
    float a = 0.024 * pow(max(h, 0.0), 1.25);
    return a * (vec2(sin(t * 0.5 + ph + h * 0.09), cos(t * 0.37 + ph * 1.3 + h * 0.07)) +
                0.35 * vec2(sin(t * 1.3 + ph * 3.0 + h * 0.3), cos(t * 1.1 + ph * 2.0 + h * 0.23)));
}

float shape2(float v) { return sin(3.14159 * sat(v)); }

vec3 pal(float h) {
    if (h < 0.3) return vec3(1.0, 0.62, 0.08);
    if (h < 0.6) return vec3(0.12, 1.0, 0.22);
    if (h < 0.8) return vec3(0.2, 0.85, 1.0);
    return vec3(1.0, 0.3, 0.8);
}

void main() {
    uint vi = uint(gl_VertexIndex);
    float u = float(vi & 1u) * 2.0 - 1.0;
    float v = sin(float(vi >> 1u) / (ROWS - 1.0) * 1.5708);
    int ty = int(inC.x * 255.0 + 0.5);
    float s1 = inC.y, s2 = inC.z, t = g.cam.w;
    float len = inA.w, hA = inB.w;
    float cy = cos(inB.x), sy = sin(inB.x), ct = cos(inB.y), st = sin(inB.y);
    vec3 d = vec3(st * cy, ct, st * sy), pe = vec3(ct * cy, -st, ct * sy), sd = vec3(-sy, 0.0, cy);
    vec3 col = vec3(0.0), spc = vec3(0.0);
    vec4 pr = vec4(0.0);
    vec2 shp = vec2(0.75, 0.7);
    float wav = 1.0, fls = 1.0;
    float hsel = hs(s1 * 13.7 + s2 * 71.3);

    switch (ty) {
        case 0: col = mix(vec3(0.11, 0.125, 0.022), vec3(0.04, 0.10, 0.04), s1); col = mix(col, vec3(0.25, 0.17, 0.025), step(0.72, s2)); pr = vec4(0.24, 0.9, 0.0, 0.0); spc = pal(hsel * 0.72); shp = vec2(0.5, 0.32); wav = 1.9; break;
        case 1: col = vec3(0.10, 0.11, 0.035); pr = vec4(0.0, 0.2, 0.0, 0.0); shp = vec2(0.05, 0.1); wav = 0.3; fls = 0.3; break;
        case 2: col = mix(vec3(0.05, 0.20, 0.16), vec3(0.12, 0.26, 0.22), s1); col = mix(col, vec3(0.30, 0.14, 0.24), step(0.85, s2)); pr = vec4(0.05, 1.0, 0.25, 0.0); spc = vec3(0.6, 1.0, 0.9); shp = vec2(0.45, 0.35); wav = 2.2; break;
        case 3: col = mix(vec3(0.02, 0.05, 0.065), vec3(0.05, 0.03, 0.08), s1); col = mix(col, vec3(0.09, 0.03, 0.09), step(0.8, s2)); pr = vec4(0.2, 0.85, 0.55, 0.02); spc = mix(vec3(0.5, 0.35, 1.0), vec3(0.2, 1.0, 0.7), step(0.6, hsel)); shp = vec2(0.7, 0.6); wav = 2.4; break;
        case 4: col = mix(vec3(0.30, 0.15, 0.02), vec3(0.42, 0.25, 0.04), s1); pr = vec4(0.2, 1.0, 0.1, 0.0); spc = vec3(1.0, 0.85, 0.5); shp = vec2(0.5, 0.4); wav = 1.8; break;
        case 5: col = mix(vec3(0.85, 0.05, 0.40), vec3(0.60, 0.10, 0.80), step(0.7, s1)); col = mix(col, vec3(0.95, 0.25, 0.55), step(0.75, s2)); pr = vec4(0.22, 0.8, 0.0, 0.30); spc = vec3(1.0, 0.35, 0.8); shp = vec2(0.6, 0.6); fls = 2.0; break;
        case 6: col = mix(vec3(0.80, 0.16, 0.16), vec3(0.92, 0.36, 0.42), s1); pr = vec4(0.06, 1.0, 0.0, 0.10); spc = vec3(1.0, 0.5, 0.5); shp = vec2(0.4, 0.3); wav = 2.0; break;
        default: col = mix(vec3(0.05, 0.40, 0.36), vec3(0.10, 0.52, 0.58), s1); pr = vec4(0.1, 0.9, 0.2, 0.04); spc = vec3(0.3, 1.0, 0.9); shp = vec2(0.6, 0.5); break;
    }
    pr.x = step(hs(s1 * 91.7 + s2 * 37.1 + inB.x), pr.x);
    float k = (inC.w - 0.3) * 2.0 + sin(t * (0.8 + s1) * fls + s2 * 40.0 + hA * 0.25) * 0.10 * fls;
    float wph = v * (3.0 + 5.0 * s2) + s1 * 30.0 + t * 1.1;
    float wv = sin(wph) * 0.12 * wav;
    float kq = k * 1.7;
    float ka = (abs(kq) < 0.06) ? 0.06 : kq;
    float sK = sin(ka * v), cK = cos(ka * v);
    vec3 c = inA.xyz + len * (d * (sK / ka) + pe * ((1.0 - cK) / ka + wv * v));
    float sl = sK + wv + cos(wph) * 0.10 * wav * v * (3.0 + 5.0 * s2);
    vec3 N = normalize(pe * cK - d * sl);
    vec3 T0 = normalize(d * cK + pe * sl);
    float tw = (s1 - 0.5) * 2.4 * v + sin(t * 0.9 + s2 * 20.0) * 0.25 * v;
    vec3 S = sd * cos(tw) + N * sin(tw);
    vec3 N2 = N * cos(tw) - sd * sin(tw);
    float shape = pow(max(sin(3.14159 * pow(max(v, 0.0), shp.x)), 0.0), shp.y);
    bool shp_ = (g.res.x == 0.0);
    float cd = distance(inA.xyz, g.cam.xyz);
    float far = FAR * g.mis.z;
    float nearK = shp_ ? 0.0 : (1.0 - ss(26.0, 40.0, cd));
    float farK = shp_ ? 1.0 : ((1.0 - ss(far * 0.8, far, cd)) * ss(0.6, 2.2, distance(c, g.cam.xyz)) * ss(len * 1.1 + 0.5, len * 2.2 + 1.2, distance(inA.xyz + d * (len * 0.5), g.cam.xyz)));
    float ruf = sin(v * 10.0 + s2 * 30.0 + t * 0.6) * inB.z * 0.36 * u * shape2(v) * nearK;
    float hw = shp_ ? ((ty == 1) ? 0.0 : max(inB.z * 0.5, 0.09) * shape) : (inB.z * 0.5 * shape);
    vec3 p = c + S * (u * farK * hw) + N2 * ruf;
    vec2 sw = sway(inA.xz, hA + (p.y - inA.y), t);
    p.x += sw.x; p.z += sw.y;

    gl_Position = g.vp * vec4(p, 1.0);
    outWp = p;
    outN = normalize(N2 + S * u * 0.55 - T0 * cos(v * 10.0 + s2 * 30.0 + t * 0.6) * u * 0.7 * nearK);
    outUv = vec2(u, v);
    outCol = col; outPr = pr; outSd = vec2(s1, s2); outSpc = spc;
}
