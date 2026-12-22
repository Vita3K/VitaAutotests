# Builds common/shaders/discard_f.gxp from common/shaders/color_f.gxp.
# Usage: python3 tools/make_discard_f.py common/shaders/color_f.gxp common/shaders/discard_f.gxp
#
# The result is color_f with a first phase in front that kills every fragment:
#   PHAS
#   VTST p1 = pa0.x - pa0.x != 0 (f32, so p1 is false)
#   KILL p1 (kills the fragments where p1 is false)
#   NOP
#   PHAS
#   NOP
#   color_f's color pack
# The header's self relative offsets that point past the code move by the added bytes, and the
# flags get the discard bits.
import struct
import sys

src, dst = sys.argv[1], sys.argv[2]
d = bytearray(open(src, 'rb').read())
code_off = 0x40 + struct.unpack_from('<I', d, 0x40)[0]
count = struct.unpack_from('<I', d, 0x3C)[0]
assert count == 2 and code_off == 0xC0
old = [struct.unpack_from('<Q', d, code_off + 8 * i)[0] for i in range(count)]
assert old[0] == 0xFA44070000000000

VTST = "01001ppps-oydrceavttiizzmhhhnnbbkkffgggggggwlluuuujjjjjjjqqqqqqq"


def encode(pattern, fields):
    bits = ['0'] * 64
    for i, ch in enumerate(pattern):
        if ch in '01':
            bits[i] = ch
    for ch, value in fields.items():
        pos = [i for i, c in enumerate(pattern) if c == ch]
        for k, i in enumerate(pos):
            bits[i] = str((value >> (len(pos) - 1 - k)) & 1)
    return int(''.join(bits), 2)


# f32 subtract test of pa0.x against pa0.x, zero test "not zero", no sign test, result to p1, no
# register write
vtst = encode(VTST, dict(p=0, s=1, o=0, y=0, d=1, r=0, c=0, e=0, a=1, v=0, t=0, i=0, z=2, m=1, h=0, n=1,
                         b=1, k=2, f=2, g=0, w=0, l=0, u=14, j=0, q=0))
kill_p1 = int("11111001" + "00" + "11000000000" + "10" + "0000001101111" + "0" * 28, 2)
code = [0xFA44010000000000, vtst, kill_p1, 0xF804014000000000, 0xFA44070000000000, 0xF800094000000000, old[1]]
added = 8 * (len(code) - count)
code_end = code_off + 8 * count
out = d[:code_off] + b''.join(struct.pack('<Q', w) for w in code) + d[code_end:]
# Only these header words are offsets. The words of the varyings and the attribute descriptor
# (0x98 on) are counts and sizes.
for o in (0x28, 0x2C, 0x40, 0x48, 0x4C, 0x68, 0x74, 0x7C, 0x84, 0x8C, 0x94):
    v = struct.unpack_from('<I', d, o)[0]
    if 0 < v < 0x200 and o + v >= code_end:
        struct.pack_into('<I', out, o, v + added)
struct.pack_into('<I', out, 0x08, struct.unpack_from('<I', d, 0x08)[0] + added)
struct.pack_into('<I', out, 0x3C, len(code))
struct.pack_into('<H', out, 0x3A, 2)
struct.pack_into('<I', out, 0x14, struct.unpack_from('<I', d, 0x14)[0] | 0x4 | 0x8)
open(dst, 'wb').write(out)
