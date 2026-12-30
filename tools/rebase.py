#!/usr/bin/env python3
"""rebase.py IN OUT: writes the game's exe as if Windows had loaded it at another address (Wine always uses the same one)."""
import struct, sys
NEW = 0x7ff6a1230000
d = bytearray(open(sys.argv[1], "rb").read())
u = lambda f, o: struct.unpack_from(f, d, o)[0]
pe = u("<I", 0x3c); opt = pe + 24; old = u("<Q", opt + 24)
sec = [struct.unpack_from("<IIII", d, opt + u("<H", pe + 20) + 40 * i + 8) for i in range(u("<H", pe + 6))]
def raw(rva): return next(rva - va + p for vs, va, rs, p in sec if va <= rva < va + rs)
r, size = struct.unpack_from("<II", d, opt + 112 + 40); r = raw(r); end = r + size; n = 0
while r < end:
    page, block = struct.unpack_from("<II", d, r)
    if not block: break
    for i in range(r + 8, r + block, 2):
        e = u("<H", i)
        if e >> 12 == 10: o = raw(page + (e & 0xfff)); struct.pack_into("<Q", d, o, u("<Q", o) + NEW - old); n += 1
    r += block
struct.pack_into("<Q", d, opt + 24, NEW)
open(sys.argv[2], "wb").write(d); print(f"{n} addresses moved, base {NEW:x}")
