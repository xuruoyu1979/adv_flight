#!/usr/bin/env python3
"""Generate the BITMAP font (chinese.ttf, magic KYSBMF1) used by adv_kys.

Usage: gen_bitmap_font.py <out.ttf> <chars.txt> [font.ttf]
Each glyph is a CELL x CELL 8-bit alpha bitmap (16x16 by default).
"""
import sys, struct
from PIL import Image, ImageDraw, ImageFont

def main():
    out = sys.argv[1]
    chars = open(sys.argv[2], encoding='utf-8').read()
    fontfile = sys.argv[3] if len(sys.argv) > 3 else '/usr/share/fonts/simhei.ttf'
    CELL = 16
    fnt = ImageFont.truetype(fontfile, CELL - 1)
    cps = sorted(set(ord(c) for c in chars if ord(c) >= 32))
    glyphs = []
    for cp in cps:
        img = Image.new('L', (CELL, CELL), 0)
        d = ImageDraw.Draw(img)
        try:
            d.text((0, 0), chr(cp), font=fnt, fill=255)
        except Exception:
            pass
        glyphs.append((cp, img.tobytes()))
    hdr_size = 32
    index_off = hdr_size
    data_off = index_off + 8 * len(glyphs)
    with open(out, 'wb') as f:
        f.write(b'KYSBMF1\0')
        f.write(struct.pack('<HHHHII', CELL, CELL, 13, CELL, len(glyphs), index_off))
        f.write(struct.pack('<I', data_off))
        f.write(b'\0\0\0\0')   # pad the header to 32 bytes (matches TTF_OpenFont)
        off = data_off
        for cp, data in glyphs:
            f.write(struct.pack('<II', cp, off))
            off += len(data)
        for cp, data in glyphs:
            f.write(data)
    # direct codepoint -> file offset table (65536 x uint32) so the ESP32 can
    # look up a glyph with a single seek+read instead of a binary search
    idx_path = out[:-4] + '.idx' if out.lower().endswith('.ttf') else out + '.idx'
    table = [0] * 65536
    off = data_off
    for cp, data in glyphs:
        if cp < 65536:
            table[cp] = off
        off += len(data)
    with open(idx_path, 'wb') as f:
        f.write(struct.pack('<65536I', *table))
    print('wrote', out, len(glyphs), 'glyphs', off, 'bytes;', idx_path)

if __name__ == '__main__':
    main()
