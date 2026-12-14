#!/usr/bin/env python3
# Rewrites the version word of the process parameters in a .velf: set_app_version.py FILE VERSION.
# The parameters start with their size, 0x34, the magic PSP2 and the format version 6, and the app's
# version is the next word.
import sys

path, version = sys.argv[1], int(sys.argv[2], 16)
data = bytearray(open(path, 'rb').read())
header = (0x34).to_bytes(4, 'little') + b'PSP2' + (6).to_bytes(4, 'little')
if data.count(header) != 1:
    sys.exit(f'{path}: the process parameters appear {data.count(header)} times, expected once')
at = data.index(header) + len(header)
data[at:at + 4] = version.to_bytes(4, 'little')
open(path, 'wb').write(data)
