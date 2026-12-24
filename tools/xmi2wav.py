#!/usr/bin/env python3
"""Convert LEGEND XMI music (GAME01..24.XMI) to WAV for adv_kys.

The DOS 金庸群侠传 LEGEND music is Miles Sound System XMI (General MIDI
instruments, 1/120 s ticks).  The device has no MIDI/fluidsynth decoder, so
the music is pre-rendered on the host to 22050 Hz 16-bit mono WAV and stored
on the SD card as  music/N.wav  (N = 1..24, matching GAME01..24).

Needs:  pip install mido pyfluidsynth  (libfluidsynth3 + a GM soundfont)
Also copies the LEGEND sound effects ATK00-23.WAV / E00-52.WAV (8-bit
11025 Hz mono) to  sound/atkNN.wav  and  sound/eNN.wav  (lower-case).

Usage: xmi2wav.py <LEGEND dir> <dst game dir> [--sf2 /usr/share/sounds/sf2/TimGM6mb.sf2]
"""
import argparse, glob, os, struct, sys, wave

RATE = 22050
SF2 = '/usr/share/sounds/sf2/TimGM6mb.sf2'


def read_delay(ev, j):
    # XMI delay = sum of 7-bit bytes (0x7F means "another byte follows")
    d = 0
    while j < len(ev) and ev[j] < 0x80:
        d += ev[j]; j += 1
        if ev[j - 1] != 0x7f:
            break
    return d, j


def read_vlq(ev, j):
    v = 0
    while True:
        c = ev[j]; j += 1
        v = (v << 7) | (c & 0x7f)
        if not (c & 0x80):
            break
    return v, j


def parse_xmi(b):
    """Parse the EVNT chunk of an XMI file.  Note-on carries note, velocity
    and a VLQ duration (no separate note-offs); delays are summed 7-bit bytes."""
    i = b.find(b'EVNT')
    if i < 0:
        raise ValueError('no EVNT chunk')
    ln = struct.unpack('>I', b[i + 4:i + 8])[0]
    ev = b[i + 8:i + 8 + ln]
    j = 0; tick = 0; out = []
    while j < len(ev):
        if ev[j] < 0x80:                     # optional delay
            d, j = read_delay(ev, j); tick += d
            if j >= len(ev):
                break
        st = ev[j]
        if st in (0xF0, 0xF7):               # sysex: skip
            j += 1
            n, j = read_vlq(ev, j); j += n
            continue
        if st == 0xFF:                       # meta
            j += 1; mt = ev[j]; j += 1
            ml, j = read_vlq(ev, j)
            data = ev[j:j + ml]; j += ml
            out.append((tick, ('meta', mt, bytes(data))))
            if mt == 0x2F:
                break
            continue
        hi = st & 0xF0
        if hi in (0x80, 0x90, 0xA0, 0xB0, 0xE0):
            d1 = ev[j + 1]; d2 = ev[j + 2]; j += 3
            if hi == 0x90 and d2 > 0:
                dur, j = read_vlq(ev, j)
                out.append((tick, ('note_on', st & 0x0F, d1, d2, dur)))
            else:
                out.append((tick, (hi, st & 0x0F, d1, d2)))
        elif hi in (0xC0, 0xD0):
            d1 = ev[j + 1]; j += 2
            out.append((tick, (hi, st & 0x0F, d1)))
        else:
            raise ValueError('unknown XMI status %02x at %d' % (st, j))
    return out


def vlq(v):
    out = [v & 0x7f]; v >>= 7
    while v:
        out.append(0x80 | (v & 0x7f)); v >>= 7
    return bytes(reversed(out))


def to_smf(evs, dst):
    """Write a 1-track standard MIDI file.  XMI tick = 1/120 s; TPQ 120 with
    tempo 500000 us/quarter -> 1 SMF tick = 1/240 s, so XMI tick * 2."""
    TPQ = 120
    SCALE = 2
    items = []
    for t, e in evs:
        if e[0] == 'note_on':
            _, ch, n, v, dur = e
            items.append((t, 1, bytes([0x90 | ch, n, v])))
            items.append((t + dur, 0, bytes([0x80 | ch, n, 0])))
        elif e[0] == 'meta':
            _, mt, data = e
            items.append((t, 0, b'\xff' + bytes([mt]) + vlq(len(data)) + data))
        else:
            hi = e[0]; ch = e[1]
            if hi in (0x80, 0x90, 0xA0, 0xB0, 0xE0):
                items.append((t, 0, bytes([hi | ch, e[2], e[3]])))
            else:
                items.append((t, 0, bytes([hi | ch, e[2]])))
    items.sort(key=lambda x: (x[0], x[1]))
    trk = bytearray()
    last = 0
    for t, pr, b in items:
        d = max(0, (t - last) * SCALE)
        trk += vlq(d) + b
        last = t
    trk += b'\x00\xff\x2f\x00'
    hdr = b'MThd' + struct.pack('>IHHH', 6, 0, 1, TPQ)
    open(dst, 'wb').write(hdr + b'MTrk' + struct.pack('>I', len(trk)) + bytes(trk))


def render_wav(mid, out_wav, sf2):
    import numpy as np
    import fluidsynth
    fs = fluidsynth.Synth(samplerate=float(RATE))
    fs.setting('synth.reverb.active', 0)
    fs.setting('synth.chorus.active', 0)
    sfid = fs.sfload(sf2)
    fs.program_select(0, sfid, 0, 0)
    fs.play_midi_file(mid)
    N = 4096
    out = []
    import time
    t0 = time.time(); quiet = 0
    while time.time() - t0 < 300:
        s = np.frombuffer(fs.get_samples(N), dtype=np.int16).reshape(-1, 2)[:, 0].copy()
        out.append(s)
        if len(out) % 20 == 0:
            if fs.get_active_voice_count() == 0 and len(out) > 50:
                quiet += 1
                if quiet >= 2:
                    break
            else:
                quiet = 0
    a = np.concatenate(out)
    nz = np.nonzero(np.abs(a) > 30)[0]
    if len(nz):
        a = a[:min(len(a), nz[-1] + int(RATE * 0.2))]
    w = wave.open(out_wav, 'wb')
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
    w.writeframes(a.astype('<i2').tobytes()); w.close()
    return len(a) / RATE


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('legend_dir')
    ap.add_argument('dst_game_dir')
    ap.add_argument('--sf2', default=SF2)
    ap.add_argument('--skip-music', action='store_true')
    args = ap.parse_args()
    music_dir = os.path.join(args.dst_game_dir, 'music')
    sound_dir = os.path.join(args.dst_game_dir, 'sound')
    os.makedirs(music_dir, exist_ok=True)
    os.makedirs(sound_dir, exist_ok=True)
    if not args.skip_music:
        for f in sorted(glob.glob(os.path.join(args.legend_dir, 'GAME*.XMI'))):
            n = int(os.path.basename(f)[4:6])
            mid = os.path.join('/tmp', '%d.mid' % n)
            wav = os.path.join(music_dir, '%d.wav' % n)
            to_smf(parse_xmi(open(f, 'rb').read()), mid)
            dur = render_wav(mid, wav, args.sf2)
            os.remove(mid)
            print('%s -> %s.wav %.1fs' % (os.path.basename(f), n, dur))
    for f in sorted(glob.glob(os.path.join(args.legend_dir, '*.WAV'))):
        base = os.path.basename(f)
        if base.upper().startswith('ATK') or base.upper().startswith('E'):
            open(os.path.join(sound_dir, base.lower()), 'wb').write(open(f, 'rb').read())
    print('sound effects:', len(os.listdir(sound_dir)))


if __name__ == '__main__':
    main()
