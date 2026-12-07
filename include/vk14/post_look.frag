#version 450
// gfx3d.rays, exposure, grade and vignette on Vulkan: the passes
// gfx3d_look.inc draws on OpenGL. p.a is (mode, spread, sun u, sun v), p.b
// the rays' colour and strength, p.c (exposure, saturation, warmth, grade on),
// p.d.x the vignette. Packed by tools/pack_post_spv.py.
layout(location = 0) in vec2 vUv;
layout(set = 0, binding = 0) uniform sampler2D uTex;
layout(set = 0, binding = 1) uniform sampler2D uRays;
layout(push_constant) uniform P { vec4 a; vec4 b; vec4 c; vec4 d; } p;
layout(location = 0) out vec4 frag;
float nexaShoulder(float x) {
    return x < 0.6 ? x : 0.6 + 0.4 * (1.0 - exp(-(x - 0.6) / 0.4));
}
void main() {
    float mode = p.a.x;
    if (mode < 0.5) {
        vec3 c = texture(uTex, vUv).rgb;
        float b = max(c.r, max(c.g, c.b));
        frag = vec4(c * smoothstep(0.78, 1.0, b), 1.0);
        return;
    }
    if (mode < 1.5) {
        vec2 stp = (p.a.zw - vUv) * (p.a.y / 40.0);
        vec2 uv = vUv;
        vec3 acc = vec3(0.0);
        float w = 1.0, tot = 0.0;
        for (int i = 0; i < 40; i++) {
            acc += texture(uTex, uv).rgb * w;
            tot += w;
            w *= 0.955;
            uv += stp;
        }
        frag = vec4(acc / tot, 1.0);
        return;
    }
    vec3 c = texture(uTex, vUv).rgb;
    c += texture(uRays, vUv).rgb * p.b.rgb * p.b.a;
    if (p.c.w > 0.5) {
        c *= p.c.x;
        if (p.c.x > 1.001 || max(c.r, max(c.g, c.b)) > 1.0)
            c = vec3(nexaShoulder(c.r), nexaShoulder(c.g), nexaShoulder(c.b));
        float l = dot(c, vec3(0.299, 0.587, 0.114));
        c = mix(vec3(l), c, p.c.y);
        c *= vec3(1.0 + p.c.z * 0.12, 1.0 + p.c.z * 0.03, 1.0 - p.c.z * 0.12);
        float d = length(vUv - 0.5) * 1.41421;
        c *= 1.0 - p.d.x * smoothstep(0.3, 1.05, d);
    }
    frag = vec4(clamp(c, 0.0, 1.0), 1.0);
}
