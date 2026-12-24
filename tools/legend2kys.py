#!/usr/bin/env python3
"""Convert the original 1996 DOS 《金庸群侠传》 LEGEND resources into an
adv_kys game tree (Cardputer ADV, 240x135 palette framebuffer).

Input: LEGEND directory (GRP/IDX RLE images, SDX/SMP submap tile packs,
MMAP/FMAP/HDGRP/EFT/FIGHT/CLOUD/TITLE/FBK/ENDWORD, ALLSIN/ALLDEF, RANGER/R1,
KDEF, TALK, WARFLD, ...).

Output layout under <dst>/:
  resource/smap/            submap tiles from SDX000..083 / SMP000..083
  resource/mmap/            MMAP.GRP (main map tiles)
  resource/head/            HDGRP.GRP (role portraits)
  resource/eft/             EFT.GRP (battle effects)
  resource/fight/fightNNN/  FIGHTNNN.GRP
  resource/cloud/           CLOUD.GRP
  resource/title/           TITLE.GRP, FBK.GRP, ENDWORD.GRP
  resource/kdef.{idx,grp}   KDEF event scripts (use_script=0)
  resource/talkutf8.txt     TALK cp950 -> utf8, one line per talk id
  resource/warfld.{idx,grp} WARFLD
  resource/war.sta          WAR.STA
  save/0.db                 KYSADV01 save built from RANGER (initial state)
  save/allsin.grp           ALLSIN.GRP (100 x 49152 B layer data)
  save/alldef.grp           ALLDEF.GRP (100 x 4400 B event data)
  config/kysmod.ini         device settings
  (font/, cc/, list/, script/, save/1..3.db stay from the old game tree)

Images are written as KYSIMG2 with 1..N highlight frames (num.png or
num_<f>.png), scaled to the panel:
  world/game sprites 0.75 (DOS 320-wide framing -> 240 px)
  UI/portraits 0.1875 (kys-cpp 1280x720 logical canvas -> 240x135)
  world sprites capped to 56 px (fragmented-heap limit on the PSRAM-less S3)

Usage: legend2kys.py <LEGEND dir> <dst game dir> [--old-game <4in1 game dir>]
"""
import argparse
import array
import os
import re
import shutil
import struct
import sys

MAGIC_IMG = b'KYSIMG2\0'
S_UI = 240.0 / 1280.0
S_WORLD = 0.75
MAX_SIDE_WORLD = 56
CUBE = (0, 24, 60, 120, 180, 255)
# adv_kys: dark-biased cube thresholds (midpoints of CUBE).  Uniform 6x6x6
# crushed the LEGEND dark red-browns (e.g. TABLE 52,20,0 -> 51,0,0, losing
# the green and turning into black patches that looked "torn").
CUBE_THR = (12, 42, 90, 150, 217)
COL = None   # 768-byte DOS palette (MMAP.COL), set in main()


def set_col(path):
    global COL
    COL = open(path, 'rb').read()
    assert len(COL) == 768


def pal_to_idx(v, col=None):
    """Map an original DOS palette index to our 6x6x6+grey palette slot."""
    c = col if col is not None else COL
    r = min(255, c[3 * v] * 4); g = min(255, c[3 * v + 1] * 4); b = min(255, c[3 * v + 2] * 4)
    return _cube(r) * 36 + _cube(g) * 6 + _cube(b)


def _cube(v):
    return 0 if v < CUBE_THR[0] else (1 if v < CUBE_THR[1] else (2 if v < CUBE_THR[2] else (3 if v < CUBE_THR[3] else (4 if v < CUBE_THR[4] else 5))))


def pal565(idx):
    if idx >= 216:
        v = (idx - 216) * 255 // 39
        r = g = b = v
    else:
        r = CUBE[idx // 36]; g = CUBE[(idx // 6) % 6]; b = CUBE[idx % 6]
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def decode_rle(grp, start, end):
    """Decode one xia-style RLE frame: hdr w,h,xoff,yoff (int16), then per-row
    RLE (row bytes, then repeat [skip, count, palette indices])."""
    if start + 8 > len(grp):
        return None
    w, h, xo, yo = struct.unpack_from('<hhhh', grp, start)
    if w <= 0 or h <= 0 or w > 400 or h > 400:
        return None
    p = start + 8
    limit = end if (end and end <= len(grp)) else len(grp)
    px = []
    for y in range(h):
        if p >= limit:
            break
        row = grp[p]; p += 1
        if row == 0:
            continue
        row_start = p
        x = 0
        while True:
            if p >= limit: break
            x += grp[p]; p += 1
            if x >= w: break
            if p >= limit: break
            solid = grp[p]; p += 1
            for _ in range(solid):
                if p >= limit or x >= w: break
                px.append((x, y, grp[p])); p += 1; x += 1
            if x >= w: break
            if p - row_start >= row: break
    return w, h, xo, yo, px


def frame_count(px):
    n = 1
    for _, _, idx in px:
        if 0xe0 <= idx <= 0xe7:
            if n in (1, 9): n = 8
        elif 0xf4 <= idx <= 0xfc:
            if n == 1: n = 9
    return n


def rot_table(f):
    """Palette slot permutation after f highlight rotations (0xe0-0xe7 and
    0xf4-0xfc are shifted by one slot as in xia grpidx.cpp)."""
    rot = list(range(256))
    for _ in range(f):
        for a, b in ((0xe0, 0xe7), (0xf4, 0xfc)):
            t = rot[b]
            for j in range(b, a, -1): rot[j] = rot[j - 1]
            rot[a] = t
    inv = [0] * 256
    for i, v in enumerate(rot): inv[v] = i
    return inv, rot


class DecodedImage:
    __slots__ = ('w', 'h', 'xo', 'yo', 'frames')
    def __init__(self, w, h, xo, yo, frames):
        self.w, self.h, self.xo, self.yo = w, h, xo, yo
        self.frames = frames   # list of bytearray (palette index, 255=transparent)


def decode_frames(grp, start, end, split=False):
    r = decode_rle(grp, start, end)
    if r is None:
        return None
    w, h, xo, yo, px = r
    n = frame_count(px) if split else 1
    frames = []
    if n == 1:
        d = bytearray([255]) * (w * h)
        for x, y, idx in px: d[y * w + x] = idx
        frames.append(d)
    else:
        for f in range(n):
            inv, _ = rot_table(f)
            d = bytearray([255]) * (w * h)
            for x, y, idx in px: d[y * w + x] = inv[idx]
            frames.append(d)
    return DecodedImage(w, h, xo, yo, frames)


def encode_img2(im, scale, max_side=None):
    pw = max(1, int(round(im.w * scale)))
    ph = max(1, int(round(im.h * scale)))
    if max_side and (pw > max_side or ph > max_side):
        k = min(max_side / float(pw), max_side / float(ph))
        pw = max(1, int(round(pw * k)))
        ph = max(1, int(round(ph * k)))
    sw, sh = im.w, im.h
    src = im.frames[0]
    if (pw, ph) == (sw, sh):
        idx = src
    else:
        idx = bytearray([255]) * (pw * ph)
        for dy in range(ph):
            sy0 = dy * sh // ph; sy1 = max(sy0 + 1, (dy + 1) * sh // ph)
            for dx in range(pw):
                sx0 = dx * sw // pw; sx1 = max(sx0 + 1, (dx + 1) * sw // pw)
                best = 255
                for y in range(sy0, min(sy1, sh)):
                    row = y * sw
                    for x in range(sx0, min(sx1, sw)):
                        v = src[row + x]
                        if v != 255: best = v; break
                    if best != 255: break
                idx[dy * pw + dx] = best
    has_a = 0
    px = array.array('H', (0 for _ in range(pw * ph)))
    for i, v in enumerate(idx):
        if v == 255:
            has_a = 1
            px[i] = 0
        else:
            px[i] = pal565(pal_to_idx(v))
    if sys.byteorder != 'little': px.byteswap()
    out = bytearray()
    out += MAGIC_IMG
    out += struct.pack('<HHHHBB', im.w, im.h, pw, ph, has_a, 0)
    out += px.tobytes()
    if has_a:
        out += bytes(0 if v == 255 else 255 for v in idx)
    return bytes(out)


def read_idx(path):
    raw = open(path, 'rb').read()
    n = len(raw) // 4
    offs = list(struct.unpack('<%dI' % n, raw[:n * 4])) if n else []
    return [0] + offs


def convert_grp_pair(idx_path, grp_path, out_dir, scale, max_side=None,
                     split=False, limit=None, transform=None):
    """Convert GRP/IDX to KYSIMG2 files (+ index.ka when offsets matter)."""
    idx = read_idx(idx_path)
    grp = open(grp_path, 'rb').read()
    os.makedirs(out_dir, exist_ok=True)
    n = len(idx) - 1
    wrote = 0
    for m in range(n):
        a = idx[m]
        b = idx[m + 1] if m + 1 < n else len(grp)
        if b <= a or b - a <= 8: continue
        if a + 8 > len(grp): continue
        w, h, xo, yo = struct.unpack_from('<hhhh', grp, a)
        if w <= 1 or h <= 1 or w > 400 or h > 400: continue
        im = decode_frames(grp, a, b, split=split)
        if im is None: continue
        if transform:
            im = transform(m, im)
            if im is None: continue
        if len(im.frames) == 1:
            data = encode_img2(im, scale, max_side)
            open(os.path.join(out_dir, f'{m}.png'), 'wb').write(data)
        else:
            for fi in range(len(im.frames)):
                d = bytearray([255]) * (im.w * im.h)
                f = im.frames[fi]
                # transform frames after scaling: re-encode each variant by
                # remapping palette indices in the frame buffer
                d[:] = f
                sub = DecodedImage(im.w, im.h, im.xo, im.yo, [d])
                data = encode_img2(sub, scale, max_side)
                open(os.path.join(out_dir, f'{m}_{fi}.png'), 'wb').write(data)
        wrote += 1
        if limit and wrote >= limit: break
    return wrote, idx, grp


def write_index_ka(idx, grp, out_dir, count):
    buf = bytearray(count * 4)
    for m in range(min(count, len(idx) - 1)):
        a = idx[m]
        if a + 8 <= len(grp):
            w, h, xo, yo = struct.unpack_from('<hhhh', grp, a)
            struct.pack_into('<hh', buf, m * 4, xo, yo)
    open(os.path.join(out_dir, 'index.ka'), 'wb').write(buf)
    # adv_kys: packed offsets for RAM lookup (see tools/gen_ktab.py)
    msk = bytearray((count + 7) // 8); bx = bytearray(); by = bytearray()
    for m in range(count):
        xo, yo = struct.unpack_from('<hh', buf, m * 4)
        if (xo == 0 and yo == 0) or not (-128 <= xo <= 127 and -128 <= yo <= 127):
            continue
        msk[m >> 3] |= 1 << (m & 7)
        bx.append(xo & 0xFF); by.append(yo & 0xFF)
    open(os.path.join(out_dir, 'index.ktab'), 'wb').write(
        struct.pack('<II', count, 0) + bytes(msk) + bytes(bx) + bytes(by))


def convert_tile_pack(sdx_path, smp_path, out_dir, base, scale, max_side):
    idx = read_idx(sdx_path)
    grp = open(smp_path, 'rb').read()
    os.makedirs(out_dir, exist_ok=True)
    n = len(idx) - 1
    wrote = 0
    for m in range(n):
        a = idx[m]
        b = idx[m + 1] if m + 1 < n else len(grp)
        if b <= a or b - a <= 8: continue
        if a + 8 > len(grp): continue
        w, h, xo, yo = struct.unpack_from('<hhhh', grp, a)
        if w <= 1 or h <= 1 or w > 400 or h > 400: continue
        im = decode_frames(grp, a, b, split=False)
        if im is None: continue
        data = encode_img2(im, scale, max_side)
        open(os.path.join(out_dir, f'{base + m}.png'), 'wb').write(data)
        wrote += 1
    return wrote, len(idx), idx, grp


# ---------------------------------------------------------------------------
# Save: RANGER (initial data) -> KYSADV01 binary save (tools/prepare_game.py
# column list from NewSave.h glz::meta<T>)
# ---------------------------------------------------------------------------
def parse_meta_tables(newsave_h):
    s = open(newsave_h, encoding='utf-8').read()
    tables = {}
    for m in re.finditer(r'struct glz::meta<([\w:]+)>\s*\{(.*?)\n\};', s, re.S):
        tname, body = m.group(1), m.group(2)
        cols = []
        for cm in re.finditer(r'"([^"]+)"\s*,\s*(&\w+::\w+|\[[^\]]*\]\s*\([^)]*\)[^,}]*\{[^}]*\}\s*[^,\n]*)', body):
            name, expr = cm.group(1), cm.group(2)
            # std::string members are exactly Name / Nick / Introduction bindings
            kind = 'str' if re.search(r'&\w+::(Name|Nick|Introduction)\b', expr) else 'int'
            cols.append((name, kind))
        tables[tname] = cols
    return tables


def cstr(b):
    return b.split(b'\0')[0]


def cstr16(b):
    s = b.decode('utf-16-le', 'replace')
    return s.split('\0')[0]


def decode_cp950(b):
    return cstr(b).decode('cp950', 'replace')


def build_save(save_grp_path, out_db, metas):
    grp = open(save_grp_path, 'rb').read()
    idx = read_idx(save_grp_path[:-4] + '.IDX')
    base = grp[idx[0]:idx[1]]
    roles = grp[idx[1]:idx[2]]
    items = grp[idx[2]:idx[3]]
    submaps = grp[idx[3]:idx[4]]
    magics = grp[idx[4]:idx[5]]
    shops = grp[idx[5]:idx[6]]

    # BaseInfo16: 12 int16 + Team[6] int16 + Items[200] {int16 id,count}
    b16 = struct.unpack_from('<%dh' % (len(base) // 2), base, 0)
    w = lambda x: struct.pack('<i', x)
    out = bytearray()
    out += b'KYSADV01'

    def write_table(name, rows):
        cols = metas[name]
        out.extend(struct.pack('<I', len(rows)))
        for row in rows:
            for (cname, kind) in cols:
                v = row.get(cname, 0 if kind == 'int' else '')
                if kind == 'int':
                    out.extend(w(int(v)))
                else:
                    bs = str(v).encode('utf-8')
                    out.extend(struct.pack('<I', len(bs)) + bs)

    # base table
    cols = metas['Save::BaseInfo']
    rows = []
    # NewSave.h order: 12 ints then 队友1..6 (Team)
    names = [c[0] for c in cols]
    vals = list(b16[:12]) + [b16[12 + i] for i in range(6)]
    row = {}
    for nm, v in zip(names, vals):
        row[nm] = v
    rows.append(row)
    write_table('Save::BaseInfo', rows)
    # bag
    bag = []
    for i in range(200):
        bag.append({'物品编号': b16[18 + i * 2], '物品数量': b16[18 + i * 2 + 1]})
    for i in range(200, 1000):
        bag.append({'物品编号': -1, '物品数量': 0})
    write_table('ItemList', bag)

    # RoleSave16 -> 182 bytes: ID,HeadID,IncLife,UnUse int16 (8B), Name[10]
    # (cp950, 8..18), Nick[10] (18..28), then 77 int16 fields.
    RS = 182
    n_roles = len(roles) // RS
    rcols = [c[0] for c in metas['Role']]
    rrows = []
    for ri in range(n_roles):
        b = roles[ri * RS:(ri + 1) * RS]
        f16 = list(struct.unpack_from('<%dh' % (RS // 2), b, 0))
        row = {}
        # RoleSave16: f16[0..3] = 编号,头像,生命成长,无用; name/nick at f16[4..13];
        # remaining 73 fields start at f16[14].
        for cname in rcols:
            if cname == '名字':
                row[cname] = decode_cp950(b[8:18])
            elif cname == '外号':
                row[cname] = decode_cp950(b[18:28])
        n_int = 0
        for cname in rcols:
            if cname in ('名字', '外号'):
                continue
            row[cname] = f16[n_int] if n_int < 4 else f16[14 + (n_int - 4)]
            n_int += 1
        rrows.append(row)
    write_table('Role', rrows)

    # ItemSave16 -> 190 bytes: ID int16 (0..2), Name[20] (2..22), Name1[10]
    # (cp950 copy, 22..42), Introduction[30] (42..72), then 59 int16.
    IS = 190
    n_items = len(items) // IS
    icols = [c[0] for c in metas['Item']]
    irows = []
    for ii in range(n_items):
        b = items[ii * IS:(ii + 1) * IS]
        f16 = list(struct.unpack_from('<%dh' % (IS // 2), b, 0))
        row = {}
        # ToolsABC ItemSave16: ID; Name[20]; Name1[10] int16; Introduction[30]; 59 int16 fields
        row['编号'] = f16[0]
        row['物品名'] = decode_cp950(b[2:22])
        row['物品说明'] = decode_cp950(b[42:72])
        k = 36
        for cname in icols:
            if cname in ('编号', '物品名', '物品说明'):
                continue
            row[cname] = f16[k]; k += 1
        irows.append(row)
    write_table('Item', irows)

    # SubMapInfoSave16 -> 52 bytes: ID int16 (0..2), Name[10] (2..12), then
    # 20 int16 fields (ExitMusic .. JumpReturnY).
    SS = 52
    n_sub = len(submaps) // SS
    scols = [c[0] for c in metas['SubMapInfo']]
    srows = []
    for si in range(n_sub):
        b = submaps[si * SS:(si + 1) * SS]
        f16 = list(struct.unpack_from('<%dh' % (SS // 2), b, 0))
        row = {}
        # SubMapInfoSave16: ID int16 (0..2), Name[10] (2..12), 20 int16 from f16[6]
        row[scols[0]] = f16[0]
        row[scols[1]] = decode_cp950(b[2:12])
        k = 6
        for cname in scols[2:]:
            row[cname] = f16[k]; k += 1
        srows.append(row)
    write_table('SubMapInfo', srows)

    # MagicSave16 -> 136 bytes: ID int16 (0..2), Name[20] (2..22), then 57 int16.
    MS = 136
    n_magics = len(magics) // MS if magics else 0
    mcols = [c[0] for c in metas['Magic']]
    mrows = []
    for mi in range(n_magics):
        b = magics[mi * MS:(mi + 1) * MS]
        f16 = list(struct.unpack_from('<%dh' % (MS // 2), b, 0))
        row = {}
        # MagicSave16: ID int16 (0..2), Name[10] (2..12), 61 int16 from f16[6]
        row[mcols[0]] = f16[0]
        row[mcols[1]] = decode_cp950(b[2:12])
        k = 6
        for cname in mcols[2:]:
            row[cname] = f16[k]; k += 1
        mrows.append(row)
    write_table('Magic', mrows)

    # ShopSave16: 5 x (id, total, price) int16 = 30 bytes
    n_shops = len(shops) // 30 if shops else 0
    shcols = [c[0] for c in metas['Shop']]
    shrows = []
    for shi in range(n_shops):
        b = shops[shi * 30:(shi + 1) * 30]
        f16 = struct.unpack_from('<15h', b, 0)
        row = {}
        for j in range(5):
            row[shcols[j * 3]] = f16[j * 3]
            row[shcols[j * 3 + 1]] = f16[j * 3 + 1]
            row[shcols[j * 3 + 2]] = f16[j * 3 + 2]
        shrows.append(row)
    write_table('Shop', shrows)
    open(out_db, 'wb').write(out)
    return len(rrows), len(irows), len(srows), len(mrows), len(shrows)


def convert_talk(talk_idx, talk_grp, out_txt):
    offs = read_idx(talk_idx)
    grp = open(talk_grp, 'rb').read()
    lines = []
    for i in range(len(offs) - 1):
        a = offs[i]
        b = offs[i + 1]
        raw = bytearray(grp[a:b])
        for j in range(len(raw)):
            if raw[j]: raw[j] ^= 0xff
        # strip control chars: text is null-terminated cp950
        raw = cstr(bytes(raw))
        try: s = raw.decode('cp950', 'replace')
        except Exception: s = raw.decode('latin-1')
        s = s.replace('*', '').replace('\r', '').replace('\n', '')
        lines.append(s)
    open(out_txt, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    return len(lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('legend')
    ap.add_argument('dst')
    ap.add_argument('--old-game', default=None,
                    help='existing converted game dir: reuse its font/, cc/, list/, script/, save/1..3.db')
    ap.add_argument('--newsave-h', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '../kys_src/src/NewSave.h'))
    ap.add_argument('--skip-images', action='store_true')
    ap.add_argument('--only', default='', help='comma separated: smap,mmap,head,eft,fight,title,cloud,save,text')
    args = ap.parse_args()
    L = args.legend
    D = args.dst
    set_col(os.path.join(L, 'MMAP.COL'))
    only = set(args.only.split(',')) if args.only else None
    os.makedirs(D, exist_ok=True)
    res = os.path.join(D, 'resource')
    os.makedirs(res, exist_ok=True)

    def want(x): return only is None or x in only

    # --- reuse non-LEGEND pieces from the existing game tree ---
    if args.old_game:
        for d in ['cc', 'list', 'script', 'font', 'config']:
            s = os.path.join(args.old_game, d)
            if os.path.isdir(s):
                t = os.path.join(D, d)
                if os.path.exists(t): shutil.rmtree(t)
                shutil.copytree(s, t)
        for f in ['1.db', '2.db', '3.db']:
            s = os.path.join(args.old_game, 'save', f)
            if os.path.exists(s):
                os.makedirs(os.path.join(D, 'save'), exist_ok=True)
                shutil.copy2(s, os.path.join(D, 'save', f))

    if not args.skip_images:
        # --- smap: SDX/SMP packs 0..83, one tile namespace per submap slot ---
        if want('smap'):
            for i in range(84):
                sdx = os.path.join(L, f'SDX{i:03d}'); smp = os.path.join(L, f'SMP{i:03d}')
                if not (os.path.exists(sdx) and os.path.exists(smp)):
                    continue
                d = os.path.join(res, f'smap{i}')
                if os.path.exists(d): shutil.rmtree(d)
                n, cnt, idx, grp = convert_tile_pack(sdx, smp, d, 0, S_WORLD, MAX_SIDE_WORLD)
                # index.ka offsets (dx/dy) from the SMP headers; smap tiles are
                # positioned by the game, dx/dy stay 0 except for the header's xoff/yoff
                write_index_ka(idx, grp, d, cnt)
                print(f'  smap{i}: {n}/{cnt}', flush=True)

        # --- mmap (main map tiles): world scale ---
        if want('mmap'):
            d = os.path.join(res, 'mmap')
            if os.path.exists(d): shutil.rmtree(d)
            n, idx, grp = convert_grp_pair(os.path.join(L, 'MMAP.IDX'), os.path.join(L, 'MMAP.GRP'), d, S_WORLD, MAX_SIDE_WORLD, split=False)
            write_index_ka(idx, grp, d, len(idx))
            print('mmap', n, len(idx))

        # --- head (portraits): UI scale, no split ---
        if want('head'):
            d = os.path.join(res, 'head')
            if os.path.exists(d): shutil.rmtree(d)
            n, idx, grp = convert_grp_pair(os.path.join(L, 'HDGRP.IDX'), os.path.join(L, 'HDGRP.GRP'), d, S_UI, None, split=False)
            print('head', n)

        # --- eft: effects, world scale, split ---
        if want('eft'):
            d = os.path.join(res, 'eft')
            if os.path.exists(d): shutil.rmtree(d)
            n, idx, grp = convert_grp_pair(os.path.join(L, 'EFT.IDX'), os.path.join(L, 'EFT.GRP'), d, S_WORLD, MAX_SIDE_WORLD, split=True)
            print('eft', n)

        # --- title: TITLE + FBK + ENDWORD at UI scale ---
        if want('title'):
            d = os.path.join(res, 'title')
            if os.path.exists(d): shutil.rmtree(d)
            n1, idx, grp = convert_grp_pair(os.path.join(L, 'TITLE.IDX'), os.path.join(L, 'TITLE.GRP'), d, S_UI, None, split=False)
            # FBK: the KYS title/logo art (136 entries) written into title at ids 100+? keep separate directory
            # ENDWORD written into title after FBK ids
            print('title', n1)

        # --- cloud ---
        if want('cloud'):
            d = os.path.join(res, 'cloud')
            if os.path.exists(d): shutil.rmtree(d)
            n, idx, grp = convert_grp_pair(os.path.join(L, 'CLOUD.IDX'), os.path.join(L, 'CLOUD.GRP'), d, S_WORLD, None, split=True)
            print('cloud', n)

        # --- fight: FIGHT###.GRP -> fight/fight### ---
        if want('fight'):
            fd = os.path.join(res, 'fight')
            os.makedirs(fd, exist_ok=True)
            for i in range(100):
                g = os.path.join(L, f'FIGHT{i:03d}.GRP'); ix = os.path.join(L, f'FIGHT{i:03d}.IDX')
                if not os.path.exists(g): continue
                d = os.path.join(fd, f'fight{i:03d}')
                if os.path.exists(d): shutil.rmtree(d)
                n, idxa, grp = convert_grp_pair(ix, g, d, S_WORLD, None, split=False)
                print(f'  fight{i:03d} {n}', flush=True)

    # --- data files ---
    if want('text') or want('save') or only is None:
        # events (kdef) + talk
        for nm in ['KDEF', 'WARFLD']:
            for ext in ['IDX', 'GRP']:
                s = os.path.join(L, f'{nm}.{ext}')
                if os.path.exists(s):
                    shutil.copy2(s, os.path.join(res, f'{nm.lower()}.{ext.lower()}'))
        if os.path.exists(os.path.join(L, 'WAR.STA')):
            shutil.copy2(os.path.join(L, 'WAR.STA'), os.path.join(res, 'war.sta'))
        nt = convert_talk(os.path.join(L, 'TALK.IDX'), os.path.join(L, 'TALK.GRP'), os.path.join(res, 'talkutf8.txt'))
        print('talk lines', nt)

    if want('save') or only is None:
        os.makedirs(os.path.join(D, 'save'), exist_ok=True)
        metas = parse_meta_tables(os.path.abspath(args.newsave_h))
        r = build_save(os.path.join(L, 'RANGER.GRP'), os.path.join(D, 'save', '0.db'), metas)
        print('save 0.db rows roles/items/submaps/magics/shops', r)
        shutil.copy2(os.path.join(L, 'ALLSIN.GRP'), os.path.join(D, 'save', 'allsin.grp'))
        shutil.copy2(os.path.join(L, 'ALLDEF.GRP'), os.path.join(D, 'save', 'alldef.grp'))

    # config
    cfg = os.path.join(D, 'config', 'kysmod.ini')
    os.makedirs(os.path.dirname(cfg), exist_ok=True)
    ini = ''
    if os.path.exists(cfg):
        ini = open(cfg, encoding='utf-8-sig').read()
    def setini(txt, key, val):
        if re.search(r'^\s*' + re.escape(key) + r'\s*=', txt, re.M | re.I):
            return re.sub(r'^\s*' + re.escape(key) + r'\s*=.*$', f'{key} = {val}', txt, flags=re.M | re.I)
        return (txt.rstrip('\n') + '\n' if txt.strip() else '') + f'{key} = {val}\n'
    for k, v in [('png_from_path', '1'), ('zip_save', '0'), ('battle_mode', '1'),
                 ('render_width', '640'), ('render_height', '360'), ('use_script', '0'),
                 ('simplified_chinese', '0')]:
        ini = setini(ini, k, v)
    open(cfg, 'w', encoding='utf-8').write(ini)
    print('done')


if __name__ == '__main__':
    main()
