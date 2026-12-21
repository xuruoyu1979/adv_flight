#!/usr/bin/env python3
"""Convert a kys-cpp '4in1' resource game/ tree for adv_kys (Cardputer ADV).

- PNG resources are rescaled to the 240x135 panel and stored in the
  KYSIMG2 raw format (logical size + downscaled RGB565 + optional alpha).
- Zip texture groups (smap.zip, mmap.zip, fight/*.zip, eft/*.zip) are
  extracted into directories of the same name.
- font/chinese.ttf is replaced by a KYSBMF1 bitmap font covering all
  characters used by the game text/scripts/source.
- save/0.zip (SQLite 1.db + s1.grp/d1.grp) is converted to the KYSADV01
  binary save + allsin.grp/alldef.grp.
- config/kysmod.ini is patched for the device (no zip textures, no zip save).

Usage: prepare_game.py <src_game_dir> <dst_game_dir> [--scale 0.1875]
"""
import io, os, re, shutil, sqlite3, struct, sys, zipfile, glob
from PIL import Image

S = 240.0 / 1280.0
# world/tile groups (smap, mmap): rendered 1:1 on the 240px panel at 0.75 scale
# (the original DOS framing is 320px wide -> 240 = 0.75; tiles 36x18 -> 27x13.5)
S_WORLD = 0.75
WORLD_GROUPS = ('smap', 'mmap', 'smap-earth', 'mmap-earth')
MAGIC_IMG = b'KYSIMG2\0'
MAGIC_SAVE = b'KYSADV01'

def enc_img2(data, lw=None, lh=None, scale=None):
    """Encode PNG bytes as KYSIMG2 bytes."""
    if scale is None: scale = S
    im = Image.open(io.BytesIO(data)).convert('RGBA')
    if lw is None: lw, lh = im.size
    im_orig = im
    pw = max(1, min(240, int(round(lw * scale))))
    ph = max(1, min(135, int(round(lh * scale))))
    # adv_kys: world sprites are drawn 1:1 at 0.75 scale; cap their pixel size
    # so a single texture never needs more than ~4.5 KB (fragmented heap on
    # the PSRAM-less target can only give ~9 KB contiguous blocks).
    if scale == S_WORLD:
        max_side = 56
        if pw > max_side or ph > max_side:
            k = min(max_side / float(pw), max_side / float(ph))
            pw = max(1, int(round(pw * k)))
            ph = max(1, int(round(ph * k)))
    # preserve aspect based on original
    if im_orig.size != (lw, lh):
        im = im_orig.resize((lw, lh), Image.LANCZOS)
    im_s = im.resize((pw, ph), Image.LANCZOS)
    px = im_s.tobytes()  # RGBA
    has_a = any(px[i] != 255 for i in range(3, len(px), 4))
    out = bytearray()
    out += MAGIC_IMG
    out += struct.pack('<HHHHBB', lw, lh, pw, ph, 1 if has_a else 0, 0)
    rgb565 = bytearray(pw * ph * 2)
    for i in range(pw * ph):
        r, g, b, a = px[i*4], px[i*4+1], px[i*4+2], px[i*4+3]
        v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        rgb565[i*2] = v & 0xFF; rgb565[i*2+1] = v >> 8
    out += rgb565
    if has_a:
        out += bytes(px[i*4+3] for i in range(pw * ph))
    return bytes(out), im_orig.size, (pw, ph), has_a

def enc_img2_dir(src_dir, dst_dir, scale=None):
    os.makedirs(dst_dir, exist_ok=True)
    n = 0
    for f in os.listdir(src_dir):
        if not f.lower().endswith('.png'): continue
        data = open(os.path.join(src_dir, f), 'rb').read()
        out, _, _, _ = enc_img2(data, scale=scale)
        open(os.path.join(dst_dir, f), 'wb').write(out)
        n += 1
    return n

def enc_img2_zip(zip_path, dst_dir, scale=None):
    os.makedirs(dst_dir, exist_ok=True)
    z = zipfile.ZipFile(zip_path)
    for name in z.namelist():
        if name.endswith('/'): continue
        data = z.read(name)
        if name.lower().endswith('.png'):
            out, _, _, _ = enc_img2(data, scale=scale)
            open(os.path.join(dst_dir, os.path.basename(name)), 'wb').write(out)
        else:
            open(os.path.join(dst_dir, os.path.basename(name)), 'wb').write(data)
    return len(z.namelist())

# ---- KYSADV01 save conversion from SQLite ----
def parse_meta_tables(newsave_h):
    s = open(newsave_h, encoding='utf-8').read()
    tables = {}
    for m in re.finditer(r'struct glz::meta<([\w:]+)>\s*\{(.*?)\n\};', s, re.S):
        tname, body = m.group(1), m.group(2)
        cols = []
        for cm in re.finditer(r'"([^"]+)"\s*,\s*(&\w+::\w+|\[[^\]]*\]\s*\([^)]*\)[^,}]*\{[^}]*\}\s*)', body):
            name, expr = cm.group(1), cm.group(2)
            kind = 'int' if '::' in expr and expr.startswith('&') else ('int' if 'return s.' in expr else 'str')
            if kind == 'int' and ('::Name' in expr or '::Nick' in expr or '::Introduction' in expr): kind = 'str'
            if kind == 'int' and re.search(r'return s\.(\w+)\s*;', expr):
                fld = re.search(r'return s\.(\w+)\s*;', expr).group(1)
                if fld in ('Name', 'Nick', 'Introduction'): kind = 'str'
            cols.append((name, kind))
        tables[tname] = cols
    return tables

def guess_kind(name):
    return 'str' if name in ('名字', '外号', '物品名', '物品说明', '名称') else 'int'

def conv_sqlite_to_adv(db_path, out_path, metas):
    c = sqlite3.connect(db_path)
    tmap = [('base', 'Save::BaseInfo'), ('bag', 'ItemList'), ('role', 'Role'), ('item', 'Item'),
            ('submap', 'SubMapInfo'), ('magic', 'Magic'), ('shop', 'Shop')]
    with open(out_path, 'wb') as f:
        f.write(MAGIC_SAVE)
        for tname, mname in tmap:
            cols = metas[mname]
            cur = c.execute(f'select * from "{tname}"')
            colnames = [d[0] for d in cur.description]
            colidx = {n: i for i, n in enumerate(colnames)}
            rows = cur.fetchall()
            f.write(struct.pack('<I', len(rows)))
            for row in rows:
                for (name, kind) in cols:
                    i = colidx.get(name, -1)
                    val = row[i] if i >= 0 else None
                    if kind == 'int':
                        try: iv = int(val) if val is not None else 0
                        except: iv = 0
                        f.write(struct.pack('<i', iv))
                    else:
                        sval = val if val is not None else ''
                        if isinstance(sval, bytes): sval = sval.decode('utf-8', 'replace')
                        bs = sval.encode('utf-8')
                        f.write(struct.pack('<I', len(bs))); f.write(bs)
    return True

def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('src'); ap.add_argument('dst')
    ap.add_argument('--newsave-h', default=os.path.join(os.path.dirname(__file__), '../kys_src/src/NewSave.h'))
    ap.add_argument('--charset', default=os.path.join(os.path.dirname(__file__), '../main/compat/charset.txt'))
    ap.add_argument('--font10-bdf', default='',
                    help='Fusion Pixel 10px BDF (zh_hant) for the FONT10 font, e.g. unzipped from '
                         'fusion-pixel-font-10px-monospaced-bdf-v2026.07.20.zip')
    args = ap.parse_args()
    SRC, DST = args.src, args.dst
    os.makedirs(DST, exist_ok=True)
    # copy plain dirs
    for d in ['cc', 'list', 'script', 'music', 'sound', 'voice', 'movie']:
        s = os.path.join(SRC, d)
        if os.path.isdir(s):
            if os.path.exists(os.path.join(DST, d)): shutil.rmtree(os.path.join(DST, d))
            shutil.copytree(s, os.path.join(DST, d))
    # config
    os.makedirs(os.path.join(DST, 'config'), exist_ok=True)
    ini = open(os.path.join(SRC, 'config', 'kysmod.ini'), encoding='utf-8-sig').read()
    def setini(txt, key, val):
        if re.search(r'^\s*' + re.escape(key) + r'\s*=', txt, re.M | re.I):
            return re.sub(r'^\s*' + re.escape(key) + r'\s*=.*$', f'{key} = {val}', txt, flags=re.M | re.I)
        return txt + f'\n{key} = {val}\n'
    ini = setini(ini, 'png_from_path', '1')
    ini = setini(ini, 'zip_save', '0')
    ini = setini(ini, 'battle_mode', '1')
    ini = setini(ini, 'render_width', '640')
    ini = setini(ini, 'render_height', '360')
    ini = setini(ini, 'use_script', '1')
    ini = setini(ini, 'simplified_chinese', '0')
    open(os.path.join(DST, 'config', 'kysmod.ini'), 'w', encoding='utf-8').write(ini)
    # resources
    res_src = os.path.join(SRC, 'resource'); res_dst = os.path.join(DST, 'resource')
    os.makedirs(res_dst, exist_ok=True)
    for name in os.listdir(res_src):
        sp = os.path.join(res_src, name); dp = os.path.join(res_dst, name)
        world = name[:-4] in WORLD_GROUPS if name.endswith('.zip') else name in WORLD_GROUPS
        sc = S_WORLD if world else None
        if name.endswith('.zip'):
            d = dp[:-4]
            if os.path.exists(d): shutil.rmtree(d)
            n = enc_img2_zip(sp, d, sc)
            print('zip', name, '->', d, n)
        elif os.path.isdir(sp):
            if os.path.exists(dp): shutil.rmtree(dp)
            n = enc_img2_dir(sp, dp, sc)
            print('dir', name, n)
        else:
            shutil.copy2(sp, dp)
    # eft subdirs (contain zips)
    eft_src = os.path.join(res_src, 'eft')
    if os.path.isdir(eft_src):
        for name in os.listdir(eft_src):
            if name.endswith('.zip'):
                sp = os.path.join(eft_src, name); d = os.path.join(res_dst, 'eft', name[:-4])
                if os.path.exists(d): shutil.rmtree(d)
                enc_img2_zip(sp, d)
        d = os.path.join(res_dst, 'eft')
        for name in os.listdir(d):
            if name.endswith('.zip'): os.remove(os.path.join(d, name))
    # fight zips
    fight_src = os.path.join(res_src, 'fight')
    if os.path.isdir(fight_src):
        for name in list(os.listdir(fight_src)):
            if name.endswith('.zip'):
                sp = os.path.join(fight_src, name); d = os.path.join(res_dst, 'fight', name[:-4])
                if os.path.exists(d): shutil.rmtree(d)
                enc_img2_zip(sp, d)
                os.remove(sp) if False else None
    # font: bitmap font
    charset = set()
    for f in glob.glob(os.path.join(DST, 'script', 'event-cifa', '*')):
        charset |= set(open(f, encoding='utf-8', errors='ignore').read())
    for rel in ['resource/talkutf8.txt', 'list/leave.txt', 'list/levelup.txt']:
        p = os.path.join(DST, rel)
        if os.path.exists(p): charset |= set(open(p, encoding='utf-8', errors='ignore').read())
    for f in glob.glob(os.path.join(os.path.dirname(__file__), '../kys_src/src/*')):
        try: charset |= set(open(f, 'rb').read().decode('utf-8', errors='ignore'))
        except: pass
    # names/descriptions stored in the save database (roles, items, submaps...)
    try:
        z0 = zipfile.ZipFile(os.path.join(SRC, 'save', '0.zip'))
        for nm in z0.namelist():
            if nm.endswith('.db'):
                charset |= set(z0.read(nm).decode('utf-8', errors='ignore'))
    except Exception:
        pass
    charset |= set(chr(i) for i in range(32, 127))
    os.makedirs(os.path.join(DST, 'font'), exist_ok=True)
    cs_path = os.path.join(DST, 'font', '_charset.tmp')
    open(cs_path, 'w', encoding='utf-8').write(''.join(sorted(charset)))
    import subprocess
    if args.font10_bdf:
        subprocess.run([sys.executable, os.path.join(os.path.dirname(__file__), 'gen_font10.py'),
                        os.path.join(DST, 'font', 'FONT10.bin'), cs_path, args.font10_bdf], check=True)
    else:
        subprocess.run([sys.executable, os.path.join(os.path.dirname(__file__), 'gen_bitmap_font.py'),
                        os.path.join(DST, 'font', 'chinese.ttf'), cs_path,
                        os.path.join(SRC, 'font', 'chinese.ttf')], check=True)
    os.remove(cs_path)
    # save 0
    os.makedirs(os.path.join(DST, 'save'), exist_ok=True)
    metas = parse_meta_tables(os.path.abspath(args.newsave_h))
    z = zipfile.ZipFile(os.path.join(SRC, 'save', '0.zip'))
    tmpdb = os.path.join(DST, 'save', '0.tmpdb')
    open(tmpdb, 'wb').write(z.read('1.db'))
    conv_sqlite_to_adv(tmpdb, os.path.join(DST, 'save', '0.db'), metas)
    os.remove(tmpdb)
    open(os.path.join(DST, 'save', 'allsin.grp'), 'wb').write(z.read('s1.grp'))
    open(os.path.join(DST, 'save', 'alldef.grp'), 'wb').write(z.read('d1.grp'))
    print('done')

if __name__ == '__main__':
    main()
