#!/usr/bin/env python3
"""Build the main-map flash data blob for adv_kys (partition `kysdata`).

Contents (all little-endian):
  header (64 bytes):
    0  magic      "KYSDMAP1"
    8  version    u32 = 1
   12  reserved   u32
   16  earth_off  u32   (raw int16 480*480, 460800 B)
   20  surface_off u32  (raw int16 480*480, 460800 B)
   24  building_off u32 (raw int16 480*480, 460800 B)
   28  buildx_off u32   (sparse: u32 n; then (u32 cell, int16 val)[])
   32  buildy_off u32   (sparse)
   36  tex_index_off u32 (u32 count * 2 words: offset u32, size u32; offset 0 = missing)
   40  tex_count  u32
   44  tex_data_off u32
   48  tex_data_size u32
   52..63 reserved

  texture format (per texture, indexed by mmap texture id):
    u16 lw, u16 lh, u16 pw, u16 ph, u8 has_alpha, u8 pad
    uint8 palette_index[pw*ph]
    uint8 alpha_bits[(pw*ph+7)/8]   (only if has_alpha)

Usage: pack_mapdata.py <LEGEND dir> <mmap resource dir> <out .bin>
"""
import os, struct, sys

W = 480
LAYER_BYTES = W * W * 2


def cube_idx(v):
    return 0 if v < 12 else 1 if v < 42 else 2 if v < 90 else 3 if v < 150 else 4 if v < 217 else 5


def pack_tex(path):
    b = open(path, 'rb').read()
    if b[:8] != b'KYSIMG2\0':
        return None
    lw, lh, pw, ph, ha, fl = struct.unpack_from('<HHHHBB', b, 8)
    n = pw * ph
    src = b[18:18 + n * 2]
    rgb = bytearray(n)
    for i in range(n):
        c = src[i * 2] | (src[i * 2 + 1] << 8)
        r = ((c >> 11) & 31) * 255 // 31
        g = ((c >> 5) & 63) * 255 // 63
        bl = (c & 31) * 255 // 31
        rgb[i] = cube_idx(r) * 36 + cube_idx(g) * 6 + cube_idx(bl)
    out = struct.pack('<HHHHBB', lw, lh, pw, ph, ha, 0) + bytes(rgb)
    if ha:
        a = b[18 + n * 2:18 + n * 2 + n]
        bits = bytearray((n + 7) // 8)
        for i in range(n):
            if a[i] >= 128:
                bits[i >> 3] |= 1 << (i & 7)
        out += bytes(bits)
    return out


def main():
    legend, mmap_dir, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    earth = open(os.path.join(legend, 'EARTH.002'), 'rb').read()
    surface = open(os.path.join(legend, 'SURFACE.002'), 'rb').read()
    building = open(os.path.join(legend, 'BUILDING.002'), 'rb').read()
    bx = open(os.path.join(legend, 'BUILDX.002'), 'rb').read()
    by = open(os.path.join(legend, 'BUILDY.002'), 'rb').read()
    assert len(earth) == LAYER_BYTES

    def sparse(raw):
        vals = struct.unpack('<%dh' % (W * W), raw)
        items = [(i, v) for i, v in enumerate(vals) if v != 0]
        out = bytearray(struct.pack('<I', len(items)))
        for i, v in items:
            out += struct.pack('<Ih', i, v)
        return bytes(out)

    # texture index: ALL mmap tiles on disk, not only the ones referenced by
    # the map layers - the main map also draws the player/ship sprites
    # (MAN_PIC_0=2501 .., SHIP_PIC_0=3715 ..) and other tiles from this group
    used = set()
    for f in os.listdir(mmap_dir):
        if f.endswith('.png') and f[:-4].isdigit():
            used.add(int(f[:-4]))
    tex_count = 8732
    index = [(0, 0)] * tex_count
    tex_blob = bytearray()
    missing = 0
    for i in sorted(used):
        p = os.path.join(mmap_dir, '%d.png' % i)
        if not os.path.exists(p):
            missing += 1
            continue
        t = pack_tex(p)
        if t is None:
            missing += 1
            continue
        index[i] = (len(tex_blob), len(t))
        tex_blob += t
    print('textures', tex_count, 'used', len(used), 'missing', missing, 'bytes', len(tex_blob))

    # layout
    hdr_size = 64
    off = hdr_size
    earth_off = off; off += len(earth)
    surface_off = off; off += len(surface)
    building_off = off; off += len(building)
    sp_bx = sparse(bx); sp_by = sparse(by)
    buildx_off = off; off += len(sp_bx)
    buildy_off = off; off += len(sp_by)
    tex_index_off = off; off += tex_count * 8
    tex_data_off = off; off += len(tex_blob)
    # dx/dy offset table (mmap/index.ka raw: count * int16 dx, int16 dy)
    oka = os.path.join(mmap_dir, 'index.ka')
    okd = open(oka, 'rb').read() if os.path.exists(oka) else b''
    off_off = off; off += len(okd)
    total = off
    buf = bytearray(total)
    struct.pack_into('<8sIIIIIIIIIIIII', buf, 0, b'KYSDMAP1', 1, 0,
                     earth_off, surface_off, building_off, buildx_off, buildy_off,
                     tex_index_off, tex_count, tex_data_off, len(tex_blob), off_off, len(okd))
    buf[earth_off:earth_off + len(earth)] = earth
    buf[surface_off:surface_off + len(surface)] = surface
    buf[building_off:building_off + len(building)] = building
    buf[buildx_off:buildx_off + len(sp_bx)] = sp_bx
    buf[buildy_off:buildy_off + len(sp_by)] = sp_by
    for i, (o, s) in enumerate(index):
        if s:
            struct.pack_into('<II', buf, tex_index_off + i * 8, o, s)   # offset relative to tex_data_off
    buf[tex_data_off:tex_data_off + len(tex_blob)] = tex_blob
    buf[off_off:off_off + len(okd)] = okd
    open(out_path, 'wb').write(buf)
    print('wrote', out_path, total, 'bytes')


if __name__ == '__main__':
    main()
