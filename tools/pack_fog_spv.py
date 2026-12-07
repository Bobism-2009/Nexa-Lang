"""Builds the Vulkan shaders of gfx3d.fog into include/gfx3d_fog_spv.inc.

    python tools/pack_fog_spv.py

include/vk14/fog.vert and fog.frag are compiled by glslc (the Vulkan SDK's,
or on PATH), stripped of debug instructions, split into byte planes and
DEFLATEd, as tools/pack_post_spv.py does for the frame effects. Edit the GLSL
there, then run this again.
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
OUT = os.path.join(ROOT, 'include', 'gfx3d_fog_spv.inc')
NAMES = ('fog.vert', 'fog.frag')


def main():
    words = []
    with tempfile.TemporaryDirectory() as tmp:
        for name in NAMES:
            out = os.path.join(tmp, name + '.spv')
            subprocess.check_call([glslc(), '--target-env=vulkan1.3', '-O', '-o', out, os.path.join(VK, name)])
            b = open(out, 'rb').read()
            words.append(strip(list(struct.unpack('<%dI' % (len(b) // 4), b))))
    flat = words[0] + words[1]
    raw = struct.pack('<%dI' % len(flat), *flat)
    planes = b''.join(raw[k::4] for k in range(4))
    zb = deflate(planes)
    text = '''// The Vulkan shaders of gfx3d.fog, written by tools/pack_fog_spv.py from
// include/vk14/fog.vert and fog.frag: debug names out, byte planes,
// DEFLATEd. %d words in %d bytes. Not edited by hand. The text goes into
// the program, inside the Vulkan renderer's namespace.
inline std::string gfx3dFogSpv() {
    return R"NEXA_FOGSPV(
static const unsigned char __nexa_fog_spvz[%d + 1] =
%s;
static const unsigned __nexa_fog_spv_vs = %d, __nexa_fog_spv_all = %d;
)NEXA_FOGSPV";
}
''' % (len(flat), len(zb), len(zb), c_string(zb), len(words[0]), len(flat))
    open(OUT, 'w', newline='\n').write(text)
    print('%s: %d words, %d bytes' % (OUT, len(flat), len(zb)))


if __name__ == '__main__':
    main()
