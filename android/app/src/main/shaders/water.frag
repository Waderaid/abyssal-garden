#version 450
layout(location = 0) out vec4 outColor;

layout(std140, set = 0, binding = 0) uniform WaterUBO {
    vec4 tm; // x = time, y = waterTexSize
} u;

const vec3 WK[10] = vec3[10](
    vec3(1, 2, 1), vec3(-2, 1, 0.9), vec3(3, 1, 0.6), vec3(1, -4, 0.5), vec3(4, 3, 0.4),
    vec3(-3, 5, 0.32), vec3(6, -2, 0.28), vec3(5, 7, 0.2), vec3(-8, 3, 0.18), vec3(2, 11, 0.14)
);

float caus(vec2 uv, float t) {
    vec2 p = uv * 6.2831853;
    vec2 i = p; float c = 0.0;
    for (int n = 1; n <= 5; ++n) {
        float tt = t * (1.0 - 3.5 / float(n));
        i = p + vec2(cos(tt - i.x) + sin(tt + i.y), sin(tt - i.y) + cos(tt + i.x));
        float s = sin(i.x + tt), k = cos(i.y + tt);
        c += abs(s * k) / (1.25 * sqrt(s * s + k * k) + 1e-4);
    }
    c = 1.17 - pow(max(c / 5.0, 0.0), 1.4);
    return pow(abs(c), 8.0);
}

void main() {
    vec2 uv = gl_FragCoord.xy / u.tm.y;
    float t = u.tm.x;
    float c = caus(uv, t * 0.45 + 23.0);
    vec2 wu = uv + 0.02 * vec2(sin(6.2831853 * (uv.y * 2.0 + 0.1 * t)), cos(6.2831853 * (uv.x * 3.0 - 0.07 * t)));
    vec2 s = vec2(0.0);
    for (int i = 0; i < 10; ++i) {
        vec3 k = WK[i];
        float sgn = ((i & 1) == 0) ? -1.0 : 1.0;
        s += k.xy * k.z * cos(dot(k.xy, wu) * 6.2831853 + t * (0.5 + 0.35 * sqrt(length(k.xy))) * sgn + float(i) * 1.7);
    }
    outColor = vec4(c, c, s * 0.06);
}
