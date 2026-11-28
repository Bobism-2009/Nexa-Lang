"""Builds gfx3d.relief's Vulkan shaders into include/gfx3d_relief_spv.inc.

    python tools/pack_relief_spv.py

The fragment shader's relief is the same GLSL the OpenGL renderers use: it is
taken from include/gfx3d_relief.inc (the R"GLSL( ... )GLSL" block), wrapped
with the Vulkan inputs, written to include/vk14/relief.frag, and compiled
with include/vk14/relief.vert by glslc (the Vulkan SDK's, or on PATH). Both
are stripped of debug instructions, split into byte planes and DEFLATEd, as
tools/pack_vk14_spv.py does for the renderer's own shaders.
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from pack_vk14_spv import strip, deflate, c_string  # noqa: E402

ROOT = os.path.join(HERE, '..')
INC = os.path.join(ROOT, 'include', 'gfx3d_relief.inc')
VK = os.path.join(ROOT, 'include', 'vk14')
OUT = os.path.join(ROOT, 'include', 'gfx3d_relief_spv.inc')

HEAD = '''#version 450
// Written by tools/pack_relief_spv.py from include/gfx3d_relief.inc: edit the
// relief there, then run the tool again.
layout(location = 0) in vec3 vCol;
layout(location = 1) in vec2 vUv;
layout(location = 2) in vec3 vRN;
layout(location = 3) in vec3 vRP;
layout(location = 4) in vec4 vLight;
layout(push_constant) uniform PC {
    mat4 vp;
    mat4 light;
    vec4 eyeDepth;
    vec4 lightAmb;
    vec4 lcolCut;
    vec4 texel;
} pc;
layout(set = 0, binding = 0) uniform sampler2D uTex;
layout(set = 0, binding = 1) uniform sampler2D uRelief;
layout(set = 0, binding = 2) uniform sampler2D uShadow;
layout(location = 0) out vec4 frag;
#define uReliefOn pc.texel.w
#define uDepth pc.eyeDepth.w
#define uEye pc.eyeDepth.xyz
#define uToLight pc.lightAmb.xyz
#define uAmb pc.lightAmb.w
#define uLcol pc.lcolCut.xyz
#define uRTexel pc.texel.xy
#define uUp vec3(0.0, 1.0, 0.0)
'''

# The light's depth picture is 1024 square. Four texels around a point,
# compared and blended by where it falls, nine of those a texel and a half
# apart: the OpenGL renderers' soft edge.
TAIL = '''float nexaSeen(vec2 q, float ref) {
  if (q.x <= 0.0 || q.x >= 1.0 || q.y <= 0.0 || q.y >= 1.0) return 0.0;
  return (ref > texture(uShadow, q).r) ? 1.0 : 0.0;
}
float nexaPcf(vec2 uv, float ref) {
  vec2 st = uv * 1024.0 - 0.5;
  vec2 b = floor(st);
  vec2 f = st - b;
  vec2 c = (b + 0.5) / 1024.0;
  float t = 1.0 / 1024.0;
  float s00 = nexaSeen(c, ref);
  float s10 = nexaSeen(c + vec2(t, 0.0), ref);
  float s01 = nexaSeen(c + vec2(0.0, t), ref);
  float s11 = nexaSeen(c + vec2(t, t), ref);
  return mix(mix(s00, s10, f.x), mix(s01, s11, f.x), f.y);
}
void main() {
  nexaRelief();
  vec4 t = texture(uTex, nexaUv);
  if (pc.lcolCut.w > 0.5 && t.a < 0.5) discard;
  vec3 c = vCol * t.rgb;
  if (pc.texel.z > 0.5 && vLight.w > 0.0) {
    vec3 p = vLight.xyz / vLight.w;
    vec2 q = p.xy * 0.5 + 0.5;
    float nl = dot(normalize(vRN), normalize(uToLight));
    if (nl > 0.0 && p.z < 1.0 && q.x > 0.0 && q.x < 1.0 && q.y > 0.0 && q.y < 1.0) {
      float ref = p.z - 0.002;
      float w = 0.0;
      for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++)
          w += nexaPcf(q + vec2(float(i), float(j)) * (1.5 / 1024.0), ref);
      w /= 9.0;
      float face = clamp(nl * 5.0, 0.0, 1.0);
      nexaSun *= 1.0 - w * face;
      c *= mix(1.0, mix(1.0, 0.42, w), face);
    }
  }
  c *= mix(vec3(nexaAo), nexaRelit, nexaSun);
  frag = vec4(c, 1.0);
}
'''


def glslc():
    for c in [shutil.which('glslc'), os.path.join(os.environ.get('VULKAN_SDK', ''), 'Bin', 'glslc')]:
        if c and (os.path.exists(c) or os.path.exists(c + '.exe')):
            return c
    sys.exit('glslc not found: install the Vulkan SDK or put glslc on PATH')


def main():
    src = open(INC, encoding='utf-8').read()
    a = src.index('R"GLSL(') + len('R"GLSL(')
    z = src.index(')GLSL"', a)
    body = '#define NEXA_GRAD textureGrad\n' + src[a:z].replace('UV', 'vUv')
    frag = HEAD + body + TAIL
    open(os.path.join(VK, 'relief.frag'), 'w', newline='\n').write(frag)
    words = []
    with tempfile.TemporaryDirectory() as tmp:
        for name in ('relief.vert', 'relief.frag'):
            out = os.path.join(tmp, name + '.spv')
            subprocess.check_call([glslc(), '--target-env=vulkan1.3', '-O', '-o', out, os.path.join(VK, name)])
            b = open(out, 'rb').read()
            words.append(strip(list(struct.unpack('<%dI' % (len(b) // 4), b))))
    flat = words[0] + words[1]
    raw = struct.pack('<%dI' % len(flat), *flat)
    planes = b''.join(raw[k::4] for k in range(4))
    zb = deflate(planes)
    text = '''// gfx3d.relief's two Vulkan shaders, written by tools/pack_relief_spv.py from
// include/vk14/relief.vert and the relief GLSL in gfx3d_relief.inc: debug
// names out, byte planes, DEFLATEd. %d words in %d bytes. Not edited by hand.
// The text goes into the program, inside the Vulkan renderer's namespace.
inline std::string gfx3dReliefSpv() {
    return R"NEXA_RLSPV(
static const unsigned char __nexa_rl_spvz[%d + 1] =
%s;
static const unsigned __nexa_rl_spv_vs = %d, __nexa_rl_spv_all = %d;
)NEXA_RLSPV";
}
''' % (len(flat), len(zb), len(zb), c_string(zb), len(words[0]), len(flat))
    open(OUT, 'w', newline='\n').write(text)
    print('relief SPIR-V: %d + %d words, %d bytes packed' % (len(words[0]), len(words[1]), len(zb)))


if __name__ == '__main__':
    main()
