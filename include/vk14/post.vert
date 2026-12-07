#version 450
// gfx3d's frame effects on Vulkan (gfx3d_post_vk.inc): a rectangle over the
// target, from the overlay's quad buffer. Packed by tools/pack_post_spv.py.
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 0) out vec2 vUv;
void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    vUv = aUv;
}
