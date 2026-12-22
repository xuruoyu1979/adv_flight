#!/usr/bin/env python3
"""Generate index.ktab files for every smap* directory of a prepared game dir.

index.ktab is a compact RAM representation of index.ka's (dx,dy) offsets so
the device does not have to open/read index.ka on SD for every tile:
    u32 count, u32 reserved, bitmask [(count+7)/8], dx bytes, dy bytes
(one byte per set bit; entries with dx==dy==0 or out of int8 range are left
out of the mask and fall back to 0,0).
"""
import os, struct, sys

def build(dirp):
    ka = os.path.join(dirp, 'index.ka')
    if not os.path.exists(ka):
        return 0
    data = open(ka, 'rb').read()
    n = len(data) // 4
    m = bytearray((n + 7) // 8)
    bx = bytearray(); by = bytearray()
    for i in range(n):
        x, y = struct.unpack_from('<hh', data, i * 4)
        if x == 0 and y == 0:
            continue
        if not (-128 <= x <= 127 and -128 <= y <= 127):
            continue
        m[i >> 3] |= 1 << (i & 7)
        bx.append(x & 0xFF); by.append(y & 0xFF)
    out = struct.pack('<II', n, 0) + bytes(m) + bytes(bx) + bytes(by)
    with open(os.path.join(dirp, 'index.ktab'), 'wb') as f:
        f.write(out)
    return len(out)

def main(argv):
    tot = 0
    for base in argv:
        if not os.path.isdir(base):
            print('skip (not a dir):', base); continue
        entries = sorted(os.listdir(base))
        # a single smap dir given directly (contains index.ka)
        if 'index.ka' in entries:
            r = build(base); tot += r; print(base, r); continue
        for d in entries:
            p = os.path.join(base, d)
            if d.startswith('smap') and os.path.isdir(p):
                r = build(p); tot += r; print(d, r)
    print('total bytes', tot)

if __name__ == '__main__':
    main(sys.argv[1:])
