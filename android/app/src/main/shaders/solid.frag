#version 450
#include "scene_bindings.glsl"

layout(location = 0) in vec3 inWp;
layout(location = 1) in vec3 inN;
layout(location = 2) in vec3 inOp;
layout(location = 3) in vec3 inOn;
layout(location = 4) flat in vec4 inM;
layout(location = 5) flat in vec4 inQ;
layout(location = 6) in float inAo;

layout(location = 0) out vec4 outColor;

struct TP { float h; float c; vec3 n; };

TP tri(vec3 p, vec3 n, float s) {
    vec3 w = pow(abs(n), vec3(4.0));
    w /= max(w.x + w.y + w.z, 1e-5);
    vec4 x = texture(sampler2D(tDetail, sRep), p.zy * s);
    vec4 y = texture(sampler2D(tDetail, sRep), p.xz * s);
    vec4 z = texture(sampler2D(tDetail, sRep), p.xy * s);
    TP o;
    o.h = x.b * w.x + y.b * w.y + z.b * w.z;
    o.c = x.a * w.x + y.a * w.y + z.a * w.z;
    vec2 a = x.rg * 2.0 - 1.0, b = y.rg * 2.0 - 1.0, c = z.rg * 2.0 - 1.0;
    o.n = vec3(0.0, a.y, a.x) * w.x + vec3(b.x, 0.0, b.y) * w.y + vec3(c.x, c.y, 0.0) * w.z;
    return o;
}

void main() {
    int mat = int(inM.x + 0.5);
    float sd = inM.y;
    float fl_ = gl_FrontFacing ? 1.0 : -1.0;
    vec3 on = normalize(inOn) * fl_;
    vec3 n0 = normalize(inN) * fl_;
    float dist = length(inWp - g.cam.xyz);
    float ts = (mat >= 2) ? inM.z : 1.0;
    TP A = tri(inOp, on, 0.1 * ts);
    TP B = tri(inOp, on, 0.43 * ts);
    TP C = tri(inOp, on, 1.9 * ts);
    TP F = tri(inOp, on, 6.7 * ts);
    float fk = ss(10.0, 1.5, dist) * float(mat <= 1);
    vec4 Wd = texture(sampler2D(tDetail, sRep), vec2(inOp.x * 0.06, (inOp.y + inOp.z) * 0.7));
    float big = texture(sampler2D(tDetail, sRep), inOp.xz * 0.013 + inOp.y * 0.021).a;
    float big2 = texture(sampler2D(tDetail, sRep), inOp.zx * 0.031 + inOp.y * 0.043 + 0.37).a;
    float sgro = 0.0;
    vec4 sk = texture(sampler2D(tDetail, sRep), vec2((inOp.x + inOp.z) * 0.33, inOp.y * 0.035));
    vec4 sk2 = texture(sampler2D(tDetail, sRep), vec2((inOp.x - inOp.z) * 1.1, inOp.y * 0.11));
    vec4 gm = texture(sampler2D(tMap, sClamp), inWp.xz / 384.0 + 0.5);
    vec3 ca = caus(inWp, dist);
    float hgt = A.h * 0.5 + B.h * 0.35 + C.h * 0.15;
    float bump = 1.7, gloss = 0.1, vao = 1.0, flu = 0.0;
    vec3 alb = vec3(0.0), emi = vec3(0.0);
    float flt = ss(0.72, 0.93, n0.y);

    if (mat <= 1) {
        float st = inOp.y * 0.55 + A.h * 1.6 + big * 5.0 + big2 * 3.0;
        float bed = hs(floor(st)), sf = fract(st);
        alb = mix(vec3(0.11, 0.12, 0.13), vec3(0.33, 0.30, 0.25), sat(A.c * 1.5 - 0.25));
        alb = mix(alb, mix(vec3(0.26, 0.19, 0.10), vec3(0.20, 0.22, 0.14), bed), ss(0.42, 0.66, big) * 0.7);
        alb *= mix(0.72, 1.15, bed) * (1.0 - 0.45 * ss(0.12, 0.0, sf) * (1.0 - abs(on.y)));
        float enc = ss(0.46, 0.6, big2 * 0.6 + B.c * 0.5) * ss(0.3, 0.6, hgt);
        alb = mix(alb, mix(vec3(0.34, 0.07, 0.10), vec3(0.40, 0.25, 0.07), ss(0.45, 0.6, A.c)) * (0.5 + 0.8 * B.h), enc * 0.75);
        alb = mix(alb, vec3(0.50, 0.50, 0.46) * (0.5 + 0.7 * C.h), ss(0.60, 0.70, B.c * 0.6 + C.c * 0.5) * 0.5);
        float alg = ss(-0.1, 0.6, n0.y) * ss(0.3, 0.52, B.c * 0.55 + big * 0.5);
        alb = mix(alb, vec3(0.035, 0.14, 0.07), alg * 0.8);
        alb *= (0.22 + 1.3 * hgt) * mix(1.0, 0.62 + 0.76 * F.h, fk);
        sgro = -ss(0.14, 0.0, sf) * (1.0 - abs(on.y)) * 1.2;
        if (mat == 0) {
            alb = mix(alb, vec3(0.13, 0.15, 0.14) * (0.55 + 0.6 * B.h), flt * gm.a * 0.7);
            float mg = flt * sat(gm.r * 1.5 - 0.45 + (B.c - 0.5) * 1.6) * ss(0.35, 0.6, A.h) * ss(-34.0, -40.0, inWp.y);
            alb = mix(alb, vec3(0.20, 0.02, 0.12) * (0.4 + 0.9 * B.h), mg * 0.8);
            flu = mg * 0.35;
            alb = mix(alb, alb * vec3(0.85, 0.8, 1.4) + vec3(0.015, 0.0, 0.05), gm.b * 0.8);
        }
    } else if (mat == 2) {
        alb = mix(vec3(0.42, 0.47, 0.48), vec3(0.10, 0.13, 0.15), ss(0.40, 0.62, sk.a * 0.6 + sk2.b * 0.5)) * (0.75 + 0.3 * B.h);
        alb = mix(alb, vec3(0.60, 0.64, 0.62), ss(0.62, 0.75, sk2.a) * 0.5);
        gloss = 0.9; bump = 0.3;
    } else if (mat == 3) {
        alb = mix(vec3(0.13, 0.085, 0.05), vec3(0.36, 0.25, 0.14), Wd.b) * (0.6 + 0.5 * B.h);
        float pk = fract(atan(inOp.z, 2.0 - inOp.y) * 7.0);
        alb *= 0.35 + 0.65 * ss(0.0, 0.12, min(pk, 1.0 - pk));
        alb = mix(alb, vec3(0.08, 0.22, 0.16), ss(0.5, 0.7, A.c) * 0.6);
        gloss = 0.2; bump = 0.7;
    } else if (mat == 4) {
        float hue = fract(sd * 7.31);
        alb = mix(vec3(0.60, 0.17, 0.08), vec3(0.64, 0.35, 0.10), fract(hue * 3.0));
        if (hue > 0.75) alb = vec3(0.44, 0.18, 0.42);
        alb *= (0.45 + 0.75 * B.h) * (0.7 + 0.3 * C.h);
        vao = inAo * inAo; gloss = 0.2; bump = 1.4; flu = 0.55;
    } else {
        float hue = fract(sd * 5.73);
        alb = mix(vec3(0.80, 0.08, 0.10), vec3(0.90, 0.22, 0.40), fract(hue * 4.0));
        if (hue > 0.7) alb = vec3(0.88, 0.42, 0.10);
        if (hue > 0.9) alb = vec3(0.55, 0.22, 0.75);
        alb *= (0.4 + 0.8 * B.h) * (0.5 + 0.9 * inAo * inAo);
        alb = mix(alb, vec3(1.0, 0.75, 0.6), ss(0.8, 1.0, inAo) * 0.35);
        emi = alb * 0.01; flu = 0.75; gloss = 0.25; bump = 1.5;
    }

    float rip = (mat == 0) ? flt * gm.a * cos((inWp.x * 0.8 + inWp.z * 0.35) * 5.0 + A.c * 9.0) * 0.65 : 0.0;
    vec3 N = normalize(qrot(inQ, normalize(on + (A.n * 0.85 + B.n * 0.65 + C.n * 0.45 * ss(60.0, 12.0, dist) + F.n * 0.5 * fk) * bump + vec3(0.8, sgro, 0.35) * vec3(rip, 1.0, rip))));
    vec3 L = g.sun.xyz, V = normalize(g.cam.xyz - inWp);
    vec4 v1 = vol(inWp + n0 * 1.5), v2 = vol(inWp + n0 * 4.5);
    float ao = (sat((v1.r - 0.5) * 8.0) * 0.55 + sat((v2.r - 0.5) * 2.7) * 0.45) * vao * ss(0.12, 0.6, hgt);
    float z = zone(inWp);
    vec3 E = sunE(inWp.y, z) * shadow9(inWp + n0 * 0.35);
    float ndl = sat(dot(N, L));
    vec3 am = (amb(inWp, N, v1.g, z) + side(inWp, N, sat((v2.r - 0.5) * 2.7), z)) * ao;
    vec3 dl = E * ndl * (0.10 + mix(vec3(0.33), ca, ss(0.1, 0.45, dot(n0, L))) * 2.5);
    vec3 c = alb * (dl + am) + emi + alb * flu * dot(dl + am, vec3(0.1, 0.5, 0.5));
    vec3 H = normalize(V + L);
    c += E * (0.25 + ca) * pow(sat(dot(N, H)), mix(10.0, 70.0, gloss)) * gloss * ndl * 1.8;
    c += (amb(inWp, reflect(-V, N), v1.g, z) + side(inWp, reflect(-V, N), sat((v2.r - 0.5) * 2.7), z)) * ao * (0.08 + gloss) * 0.6 * pow(1.0 - sat(dot(N, V)), 2.5);
    outColor = fin(fog(c, inWp, z));
}
