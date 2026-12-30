#ifndef ABYSSAL_COMMON_GLSL
#define ABYSSAL_COMMON_GLSL

layout(std140, set = 0, binding = 0) uniform GlobalUBO {
    mat4 vp;
    mat4 sm;
    vec4 cam;       // xyz = eye pos, w = time
    vec4 right;     // xyz = right
    vec4 up;        // xyz = up
    vec4 fwd;       // xyz = fwd, w = near
    vec4 sun;       // xyz = sun dir, w = purple zone [0..1]
    vec4 res;       // x = W, y = H, z = 1/W, w = 1/H (res.x == 0 in shadow pass)
    vec4 mis;       // x = expo, y = rays, z = det, w = srgbTarget (1.0 if swapchain is SRGB)
    vec4 tanBounds; // x = tanL, y = tanR, z = tanD, w = tanU
} g;

const vec3 SIG  = vec3(0.058, 0.0235, 0.0195);
const vec3 KD   = vec3(0.056, 0.0245, 0.0170);
const vec3 WCOL = vec3(0.16, 0.58, 0.90);
const vec3 KDZ  = vec3(0.034, 0.023, 0.018);
const vec3 PCOL = vec3(0.58, 0.66, 0.98);
const vec3 SUNC = vec3(1.7, 1.6, 1.45);
const vec3 KDF  = vec3(0.043, 0.045, 0.042);
const float TAU = 6.2831853;

float sat(float x) { return clamp(x, 0.0, 1.0); }
vec3 sat3(vec3 x) { return clamp(x, vec3(0.0), vec3(1.0)); }
float ss(float a, float b, float x) { float t = clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
float hs(float x) { return fract(sin(x * 127.1) * 43758.5453); }
vec3 kd(float z) { return mix(KD, KDZ, z); }
vec3 sg(float z) { return mix(SIG, vec3(0.034, 0.026, 0.022), z); }
vec4 fin(vec3 c) { return vec4(min(max(c, vec3(0.0)), vec3(40.0)), 1.0); }

vec3 fogIn(vec3 ro, vec3 rd, float d, float z, vec3 sun) {
    vec3 k = mix(KD, KDF, z);
    vec3 a = sg(z) - k * rd.y;
    vec3 I = (1.0 - exp(-a * d)) / a;
    float mu = max(dot(rd, sun), 0.0);
    float m2 = mu * mu;
    return mix(WCOL, PCOL, z) * sg(z) * exp(k * ro.y) * I * (1.22 + 0.3 * m2 * m2);
}

vec3 qrot(vec4 q, vec3 v) {
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

#endif
