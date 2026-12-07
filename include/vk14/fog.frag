#version 450
// gfx3d.fog on Vulkan, after the scene: each pixel's distance from its depth,
// the same linear fog the OpenGL renderers work out per pixel, blended over
// what was drawn (fog colour, alpha = how much fog). The clear colour has no
// depth and is left alone, as OpenGL leaves it.
layout(set = 0, binding = 0) uniform sampler2D uDepth;
// col.rgb: the fog's colour. p: start, end, and two terms of the projection
// (m[10], m[14]) that turn a depth back into a distance.
layout(push_constant) uniform PC { vec4 col; vec4 p; } pc;
layout(location = 0) out vec4 frag;
void main() {
    float z = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
    if (z >= 1.0) discard;
    float dist = pc.p.w / (z * 2.0 - 1.0 + pc.p.z);
    float span = pc.p.y - pc.p.x;
    float f = span > 0.0001 ? clamp((pc.p.y - dist) / span, 0.0, 1.0) : 1.0;
    frag = vec4(pc.col.rgb, 1.0 - f);
}
