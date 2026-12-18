#!/usr/bin/env python3
"""Generate a FONT10 (10x10, 1bpp) binary font from a BDF (Fusion Pixel 10px).

Usage: gen_font10.py <out.bin> <charset.txt> <bdf>

File layout (same as sdlpal-embedded FONT10):
  header 32 bytes: 'FONT10\0\0' u16 version, u16 header_bytes, u32 glyph_count,
                   u16 record_bytes, u8 cell_w, u8 cell_h, u8 ascent, u8 descent,
                   u8 reserved, u32 payload_crc32, u32 total_bytes
  records (16 bytes each, sorted by codepoint): u16 codepoint, u8 advance,
                 13-byte 1bpp bitmap (bit (y*10+x): byte bit>>3, mask 0x80>>(bit&7))
Also writes <out>.idx: 65536 x u32 record file offset (0 = missing).
"""
import sys, struct, zlib

CELL_W = CELL_H = 10
BITMAP_BYTES = 13
RECORD_BYTES = 16
HEADER_BYTES = 32
MAGIC = b'FONT10\0\0'

def parse_bdf(path, want):
    font_bbox = None
    ascent = descent = None
    glyphs = {}
    lines = open(path, encoding='utf-8', errors='ignore').read().split('\n')
    i = 0
    n = len(lines)
    cur = None
    while i < n:
        ln = lines[i].strip()
        if ln.startswith('FONTBOUNDINGBOX'):
            p = ln.split(); font_bbox = tuple(int(x) for x in p[1:5])
        elif ln.startswith('FONT_ASCENT'):
            ascent = int(ln.split()[1])
        elif ln.startswith('FONT_DESCENT'):
            descent = int(ln.split()[1])
        elif ln.startswith('STARTCHAR'):
            cur = {'enc': None, 'dwidth': None, 'bbx': None, 'bitmap': []}
        elif cur is not None:
            if ln.startswith('ENCODING'):
                cur['enc'] = int(ln.split()[1])
            elif ln.startswith('DWIDTH'):
                cur['dwidth'] = int(ln.split()[1])
            elif ln.startswith('BBX'):
                cur['bbx'] = tuple(int(x) for x in ln.split()[1:5])
            elif ln == 'BITMAP':
                i += 1
                while i < n and lines[i].strip() != 'ENDCHAR':
                    cur['bitmap'].append(lines[i].strip())
                    i += 1
                if cur['enc'] is not None and cur['enc'] in want:
                    glyphs[cur['enc']] = cur
                cur = None
        i += 1
    return font_bbox, ascent, descent, glyphs

def bitmap_of(g, font_bbox):
    w, h, xoff, yoff = g['bbx']
    rows = g['bitmap']
    # bit rows are stored MSB-first, each row padded to whole bytes
    row_bytes = (w + 7) // 8
    cell_left = font_bbox[2]
    cell_top = font_bbox[3] + font_bbox[1] - 1
    glyph_top = yoff + h - 1
    dx = xoff - cell_left
    dy = cell_top - glyph_top
    bitmap = bytearray(BITMAP_BYTES)
    for ry in range(h):
        if ry >= len(rows): break
        rb = bytes.fromhex(rows[ry])
        for rx in range(w):
            if rx // 8 >= len(rb): break
            if not (rb[rx // 8] & (0x80 >> (rx & 7))): continue
            x = dx + rx; y = dy + ry
            if 0 <= x < CELL_W and 0 <= y < CELL_H:
                bit = y * CELL_W + x
                bitmap[bit >> 3] |= 0x80 >> (bit & 7)
    return bytes(bitmap)

def main():
    out, charset_file, bdf = sys.argv[1], sys.argv[2], sys.argv[3]
    chars = open(charset_file, encoding='utf-8').read()
    want = set(ord(c) for c in chars if 0x20 <= ord(c) <= 0xFFFF and not (0xD800 <= ord(c) <= 0xDFFF))
    font_bbox, ascent, descent, glyphs = parse_bdf(bdf, want)
    print('bdf glyphs for charset:', len(glyphs), 'of', len(want))
    cps = sorted(cp for cp in glyphs if cp >= 0x20)
    data_off = HEADER_BYTES
    recs = bytearray()
    table = [0] * 65536
    for cp in cps:
        g = glyphs[cp]
        adv = g['dwidth'] if g['dwidth'] is not None else (10 if cp >= 0x80 else 5)
        adv = max(0, min(255, adv))
        table[cp] = data_off + len(recs)
        recs += struct.pack('<HB', cp, adv) + bitmap_of(g, font_bbox)
    payload_crc = zlib.crc32(recs) & 0xFFFFFFFF
    total = HEADER_BYTES + len(recs)
    hdr = MAGIC + struct.pack('<HHIHBBBBHII', 1, HEADER_BYTES, len(cps), RECORD_BYTES,
                              CELL_W, CELL_H, ascent if ascent is not None else 9,
                              descent if descent is not None else 1, 0, payload_crc, total)
    assert len(hdr) == HEADER_BYTES, len(hdr)
    with open(out, 'wb') as f:
        f.write(hdr); f.write(recs)
    idx = out[:-4] + '.idx' if out.lower().endswith('.bin') else out + '.idx'
    with open(idx, 'wb') as f:
        f.write(struct.pack('<65536I', *table))
    print('wrote', out, len(cps), 'glyphs', total, 'bytes;', idx)

if __name__ == '__main__':
    main()
