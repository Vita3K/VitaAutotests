#!/usr/bin/env python3
"""Makes the color_*_raw_f shaders of render_color_precision from libvita2d's color_f.

color_f declares its COLOR0 input as a float4 in pa0..pa3, and its only instruction packs pa0..pa3
to halves in pa0..pa1, which become the output. Each shader made here declares COLOR0 in another
format and writes that instruction to the temporaries r0..r1 instead, so the output is the first
two registers of the input as the hardware iterated it, bit for bit.

Every offset below is checked against the bytes of color_f before it is changed.

Usage: color_input_shaders.py common/shaders
"""
import struct
import sys
from pathlib import Path

BINARY_GUID = 0x0C
PRIMARY_REG_COUNT = 0x30
TEMP_REG_COUNT = 0x34
# The COLOR0 descriptor: attribute_info, resource_index, size, component_info
COLOR0_INFO = 0xAC
COLOR0_SIZE = 0xB4
# VPCKF16F32 pa0.xyzw (pa0.xyzw pa2.xyzw)
PACK = 0xC8
PACK_TO_PA0 = 0x40800D7EA0198002
DEST_BANK_SEL = 3 << 32  # 2 is a primary attribute, 0 a temporary

# The type bits of a COLOR0 input (0x30100000 of attribute_info), and how many registers it takes
# (size >> 4, less one). Half is how Unity's shaders declare it.
FORMATS = {
    "float": (0x00100000, 0x30),
    "half": (0x20000000, 0x10),
    "fixed": (0x10000000, 0x10),
    "uchar": (0x00000000, 0x00),
}


def main() -> None:
    folder = Path(sys.argv[1])
    source = (folder / "color_f.gxp").read_bytes()
    (info,) = struct.unpack_from("<I", source, COLOR0_INFO)
    assert info == 0x0ED0A00F and struct.unpack_from("<I", source, COLOR0_SIZE) == (0x30,)
    assert struct.unpack_from("<Q", source, PACK) == (PACK_TO_PA0,)
    assert struct.unpack_from("<HHI", source, PRIMARY_REG_COUNT) == (4, 2, 0)

    for index, (name, (type_bits, size)) in enumerate(FORMATS.items()):
        data = bytearray(source)
        struct.pack_into("<I", data, COLOR0_INFO, (info & ~0x30100000) | type_bits)
        struct.pack_into("<I", data, COLOR0_SIZE, size)
        struct.pack_into("<Q", data, PACK, PACK_TO_PA0 & ~DEST_BANK_SEL)
        struct.pack_into("<I", data, TEMP_REG_COUNT, 2)
        # Another program to the shader patcher, which may tell programs apart by it
        struct.pack_into("<I", data, BINARY_GUID, struct.unpack_from("<I", source, BINARY_GUID)[0] ^ (index + 1))
        (folder / f"color_{name}_raw_f.gxp").write_bytes(data)


if __name__ == "__main__":
    main()
