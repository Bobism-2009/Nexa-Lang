#version 450
// gfx3d.bloom on Vulkan: the passes gfx3d_bloom.inc draws on OpenGL. p.a is
// (mode, texel x, texel y, strength). Packed by tools/pack_post_spv.py.
layout(location = 0) in vec2 vUv;
layout(set = 0, binding = 0) uniform sampler2D uTex;
layout(set = 0, binding = 1) uniform sampler2D uBloom;
layout(push_constant) uniform P { vec4 a; vec4 b; vec4 c; vec4 d; } p;
layout(location = 0) out vec4 frag;
void main() {
    float mode = p.a.x;
    vec2 t = p.a.yz;
    if (mode < 0.5) {
        vec3 c = texture(uTex, vUv).rgb;
        float b = max(c.r, max(c.g, c.b));
        frag = vec4(c * smoothstep(0.72, 1.0, b) * 2.0, 1.0);
    } else if (mode < 1.5) {
        vec3 c = texture(uTex, vUv).rgb * 0.227027;
        c += texture(uTex, vUv + t).rgb * 0.1945946;
        c += texture(uTex, vUv - t).rgb * 0.1945946;
        c += texture(uTex, vUv + t * 2.0).rgb * 0.1216216;
        c += texture(uTex, vUv - t * 2.0).rgb * 0.1216216;
        c += texture(uTex, vUv + t * 3.0).rgb * 0.054054;
        c += texture(uTex, vUv - t * 3.0).rgb * 0.054054;
        c += texture(uTex, vUv + t * 4.0).rgb * 0.016216;
        c += texture(uTex, vUv - t * 4.0).rgb * 0.016216;
        frag = vec4(c, 1.0);
    } else if (mode < 2.5) {
        frag = vec4(texture(uTex, vUv).rgb + texture(uBloom, vUv).rgb * 1.65, 1.0);
    } else {
        frag = vec4(texture(uTex, vUv).rgb + texture(uBloom, vUv).rgb * p.a.w, 1.0);
    }
}
