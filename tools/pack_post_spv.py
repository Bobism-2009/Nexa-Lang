"""Builds the Vulkan shaders of gfx3d's frame effects into include/gfx3d_post_spv.inc.

    python tools/pack_post_spv.py

include/vk14/post.vert, post_bloom.frag and post_look.frag are compiled by
glslc (the Vulkan SDK's, or on PATH), stripped of debug instructions, split
into byte planes and DEFLATEd, as tools/pack_vk14_spv.py does for the
renderer's own shaders. Edit the GLSL there, then run this again.
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from pack_vk14_spv import strip, deflate, c_string  # noqa: E402
from pack_relief_spv import glslc  # noqa: E402

ROOT = os.path.join(HERE, '..')
VK = os.path.join(ROOT, 'include', 'vk14')
OUT = os.path.join(ROOT, 'include', 'gfx3d_post_spv.inc')
NAMES = ('post.vert', 'post_bloom.frag', 'post_look.frag')


def main():
    words = []
    with tempfile.TemporaryDirectory() as tmp:
        for name in NAMES:
            out = os.path.join(tmp, name + '.spv')
            subprocess.check_call([glslc(), '--target-env=vulkan1.3', '-O', '-o', out, os.path.join(VK, name)])
            b = open(out, 'rb').read()
            words.append(strip(list(struct.unpack('<%dI' % (len(b) // 4), b))))
    flat = words[0] + words[1] + words[2]
    raw = struct.pack('<%dI' % len(flat), *flat)
    planes = b''.join(raw[k::4] for k in range(4))
    zb = deflate(planes)
    text = '''// The Vulkan shaders of gfx3d's frame effects, written by
// tools/pack_post_spv.py from include/vk14/post.vert, post_bloom.frag and
// post_look.frag: debug names out, byte planes, DEFLATEd. %d words in %d
// bytes. Not edited by hand. The text goes into the program, inside the
// Vulkan renderer's namespace.
inline std::string gfx3dPostSpv() {
    return R"NEXA_PPSPV(
static const unsigned char __nexa_pp_spvz[%d + 1] =
%s;
static const unsigned __nexa_pp_spv_vs = %d, __nexa_pp_spv_bloom = %d, __nexa_pp_spv_all = %d;
)NEXA_PPSPV";
}
''' % (len(flat), len(zb), len(zb), c_string(zb), len(words[0]), len(words[1]), len(flat))
    open(OUT, 'w', newline='\n').write(text)
    print('%s: %d words, %d bytes' % (OUT, len(flat), len(zb)))


if __name__ == '__main__':
    main()
