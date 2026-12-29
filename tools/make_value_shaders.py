# Builds common/shaders/value_v.gxp and value_f.gxp from color_v.gxp and color_f.gxp.
# Usage: python3 tools/make_value_shaders.py common/shaders
#
# A vertex color is limited to 0 to 1 on its way to the fragment program, a texture coordinate is not. So here the four
# parts of aColor are the first texture coordinate:
# - value_v has a position and texture coordinate 0 with four parts as its outputs, instead of a position and color 0
# - value_f reads texture coordinate 0 as four floats, instead of color 0
# Both kinds use the same registers, so the code stays as it is.
import struct
import sys
from pathlib import Path


def change(source, target, words):
    program = bytearray(source.read_bytes())
    for offset, old, new in words:
        assert struct.unpack_from('<I', program, offset)[0] == old
        struct.pack_into('<I', program, offset, new)
    target.write_bytes(program)


shaders = Path(sys.argv[1])
# The outputs besides the texture coordinates, then the parts of each texture coordinate
change(shaders / 'color_v.gxp', shaders / 'value_v.gxp', [(0xA8, 0x08001800, 0x08001000), (0xAC, 0, 7)])
# What the first input is
change(shaders / 'color_f.gxp', shaders / 'value_f.gxp', [(0xAC, 0x0ED0A00F, 0x0EC0000F)])
