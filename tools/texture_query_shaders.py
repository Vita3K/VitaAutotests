#!/usr/bin/env python3
"""Makes the texture_*_query_f shaders of render_texture_query_format from libvita2d's texture_f.

texture_f has no instructions: its one texture query samples tex into pa0..pa1 as half4, and those
registers are the output. The query's descriptor says the type the texture unit returns, in bits 4
and 5 of component_info (2 for half), and how many registers that takes, less one, in bits 6 and 7
of size. Each shader made here asks for another type, so the output is the first two registers of
what the texture unit returned for it, bit for bit.

Every offset below is checked against the bytes of texture_f before it is changed.

Usage: texture_query_shaders.py common/shaders
"""
import struct
import sys
from pathlib import Path

BINARY_GUID = 0x0C
PRIMARY_REG_COUNT = 0x30
# The texture query's descriptor: attribute_info, resource_index, size, component_info
QUERY_SIZE = 0xB4
QUERY_COMPONENT_INFO = 0xB8

# The type a query returns, and the registers it takes
TYPES = {
    "float": (3, 4),
    "half": (2, 2),
    "type1": (1, 2),
    "type0": (0, 2),
}


def main() -> None:
    folder = Path(sys.argv[1])
    source = (folder / "texture_f.gxp").read_bytes()
    assert struct.unpack_from("<4I", source, 0xAC) == (0xF900, 0, 0x40, 0x20)
    assert struct.unpack_from("<HH", source, PRIMARY_REG_COUNT) == (2, 2)

    for index, (name, (type_bits, registers)) in enumerate(TYPES.items()):
        data = bytearray(source)
        struct.pack_into("<I", data, QUERY_COMPONENT_INFO, type_bits << 4)
        struct.pack_into("<I", data, QUERY_SIZE, (registers - 1) << 6)
        struct.pack_into("<H", data, PRIMARY_REG_COUNT, max(registers, 2))
        # Another program to the shader patcher, which may tell programs apart by it
        struct.pack_into("<I", data, BINARY_GUID, struct.unpack_from("<I", source, BINARY_GUID)[0] ^ (0x10 + index))
        (folder / f"texture_{name}_query_f.gxp").write_bytes(data)


if __name__ == "__main__":
    main()
