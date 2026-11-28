#version 450
// gfx3d.relief on Vulkan: the corners arrive in world space, so the camera's
// and the light's matrices are the same for every shape.
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aCol;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aNrm;
layout(push_constant) uniform PC {
    mat4 vp;
    mat4 light;
    vec4 eyeDepth;
    vec4 lightAmb;
    vec4 lcolCut;
    vec4 texel;
} pc;
layout(location = 0) out vec3 vCol;
layout(location = 1) out vec2 vUv;
layout(location = 2) out vec3 vRN;
layout(location = 3) out vec3 vRP;
layout(location = 4) out vec4 vLight;
void main() {
    vec4 c = pc.vp * vec4(aPos, 1.0);
    c.z = c.z * 0.5 + c.w * 0.5;
    gl_Position = c;
    vec4 l = pc.light * vec4(aPos, 1.0);
    l.z = l.z * 0.5 + l.w * 0.5;
    vLight = l;
    vCol = aCol;
    vUv = aUv;
    vRN = aNrm;
    vRP = aPos;
}
