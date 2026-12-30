#version 450
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform texture2D tSrc;
layout(set = 0, binding = 1) uniform sampler sClamp;
layout(push_constant) uniform PC { int mode; } pc;

// mode 0 = fsMip, 1 = fsDown0, 2 = fsDown, 3 = fsUp
vec2 uvOf(vec2 fc, float k) { return fc * k / vec2(textureSize(sampler2D(tSrc, sClamp), 0)); }
vec4 kar(vec3 c) { float w = 1.0 / (1.0 + max(c.r, max(c.g, c.b))); return vec4(c * w, w); }

void main() {
    vec2 fc = gl_FragCoord.xy;
    vec2 texSz = vec2(textureSize(sampler2D(tSrc, sClamp), 0));
    if (pc.mode == 0) {
        outColor = textureLod(sampler2D(tSrc, sClamp), uvOf(fc, 2.0), 0.0);
    } else if (pc.mode == 1) {
        vec2 uv = uvOf(fc, 2.0), e = 1.0 / texSz;
        vec4 a = kar(min(textureLod(sampler2D(tSrc, sClamp), uv + e * vec2(-1, -1), 0.0).rgb, vec3(24.0)));
        vec4 b = kar(min(textureLod(sampler2D(tSrc, sClamp), uv + e * vec2( 1, -1), 0.0).rgb, vec3(24.0)));
        vec4 c = kar(min(textureLod(sampler2D(tSrc, sClamp), uv + e * vec2(-1,  1), 0.0).rgb, vec3(24.0)));
        vec4 d = kar(min(textureLod(sampler2D(tSrc, sClamp), uv + e * vec2( 1,  1), 0.0).rgb, vec3(24.0)));
        vec4 m = a + b + c + d;
        outColor = vec4(m.rgb / max(m.a, 1e-5), 1.0);
    } else if (pc.mode == 2) {
        vec2 uv = uvOf(fc, 2.0), e = 1.0 / texSz;
        outColor = (textureLod(sampler2D(tSrc, sClamp), uv + e * vec2(-1, -1), 0.0) +
                    textureLod(sampler2D(tSrc, sClamp), uv + e * vec2( 1, -1), 0.0) +
                    textureLod(sampler2D(tSrc, sClamp), uv + e * vec2(-1,  1), 0.0) +
                    textureLod(sampler2D(tSrc, sClamp), uv + e * vec2( 1,  1), 0.0)) * 0.25;
    } else {
        vec2 uv = uvOf(fc, 0.5), e = 0.75 / texSz;
        outColor = (textureLod(sampler2D(tSrc, sClamp), uv + e * vec2(-1, -1), 0.0) +
                    textureLod(sampler2D(tSrc, sClamp), uv + e * vec2( 1, -1), 0.0) +
                    textureLod(sampler2D(tSrc, sClamp), uv + e * vec2(-1,  1), 0.0) +
                    textureLod(sampler2D(tSrc, sClamp), uv + e * vec2( 1,  1), 0.0)) * 0.25;
    }
}
