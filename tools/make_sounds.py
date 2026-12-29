#!/usr/bin/env python3
"""ANetCHECKERS sound effects: writes src/sound_data.c and src/sound_ids.h.
Every sound is built here from noise, ringing modes and moving
filters -- no recordings.  Needs numpy, and ffmpeg to pack them.

  python3 tools/make_sounds.py [--wav DIR]     (--wav: also save them, to listen)

They are 32 kHz mono IMA ADPCM .wav files, which every libsndfile reads.
SyncTERM keeps them in its cache, so each is sent once per BBS."""
import sys, subprocess, hashlib, pathlib, tempfile
import numpy as np
SR = 32000; ROOT = pathlib.Path(__file__).resolve().parent.parent
rng = np.random.RandomState(1)
def T(d): return np.arange(int(d * SR)) / SR
def noise(d): return rng.randn(int(d * SR))
def curve(d, *pts):
    """straight lines through (second, value)"""
    return np.interp(T(d), [p[0] for p in pts], [p[1] for p in pts])
def decay(d, t, a=.002): x = T(d); return np.minimum(1, x / a) * np.exp(-x / t)
def shape(x, gain):
    """filter that changes with time: gain(freqs, seconds) -> amplitude"""
    n, h = 1024, 256; w = np.hanning(n + 1)[:n]; p = np.concatenate([np.zeros(n), x, np.zeros(2 * n)]); out = np.zeros(len(p)); f = np.fft.rfftfreq(n, 1 / SR)
    for i in range(0, len(p) - n, h): out[i:i + n] += np.fft.irfft(np.fft.rfft(p[i:i + n] * w) * gain(f, max(0, (i - n / 2) / SR)), n) * w
    return out[n:n + len(x)] / 1.5
def band(x, c, octs=.6):
    """keep around c Hz (a number, or (second, Hz) points)"""
    c = [(0, c), (9, c)] if np.isscalar(c) else c; a, b = [p[0] for p in c], np.log2([p[1] for p in c]); return shape(x, lambda f, t: np.exp(-((np.log2(np.maximum(f, 10)) - np.interp(t, a, b)) / octs) ** 2))
def low(x, c): return shape(x, lambda f, t: 1 / (1 + (f / c) ** 4))
def high(x, c): return shape(x, lambda f, t: 1 - 1 / (1 + (f / c) ** 4))
def ring(d, modes, a=.0008):
    """struck metal, wood, glass: (Hz, seconds to die, loudness)"""
    x = T(d); return sum(g * np.sin(2 * np.pi * f * x + i) * np.exp(-x / t) for i, (f, t, g) in enumerate(modes)) * np.minimum(1, x / a)
def thump(d, f0, f1, t): x = T(d); f = f1 + (f0 - f1) * np.exp(-x / .025); return np.sin(2 * np.pi * np.cumsum(f) / SR) * decay(d, t)
def mix(d, *parts):
    """(second, loudness, sound)"""
    o = np.zeros(int(d * SR))
    for at, g, s in parts: i = int(at * SR); n = min(len(s), len(o) - i); o[i:i + n] += s[:n] * g
    return o
def n1(x): return x / (np.abs(x).max() + 1e-9)
def drive(x, k): return np.tanh(n1(x) * k) / np.tanh(k)
def room(x, t=.25, wet=.2, bright=4000):
    n = int(t * 3 * SR); ir = low(noise(t * 3) * np.exp(-np.arange(n) / SR / t), bright); ir[:int(.008 * SR)] = 0; ir /= np.sqrt((ir ** 2).sum()); m = len(x) + n; f = np.fft.rfft(x, 2 ** int(np.ceil(np.log2(m)))) * np.fft.rfft(ir, 2 ** int(np.ceil(np.log2(m)))); return x + np.fft.irfft(f)[:len(x)] * wet
def sweep(d, *pts): return 2 * np.pi * np.cumsum(curve(d, *pts)) / SR
def saw(ph): return 2 * ((ph / (2 * np.pi)) % 1) - 1
def steel(d, f, t): return ring(d, [(f * r, t * q, g) for r, q, g in ((1, 1, .6), (1.483, .8, .9), (2.09, .75, .8), (2.756, .6, .9), (3.41, .5, .6), (4.27, .42, .6), (5.404, .3, .5), (6.61, .25, .35), (7.9, .18, .3))])

# ---- the sounds ----
def tone(d, f, t, a=.004): return ring(d, [(f, t, 1), (f * 2, t * .6, .4), (f * 3, t * .4, .22), (f * 1.004, t, .5)], a)
def notes(d, *n): return mix(d, *[(t, g, tone(min(d - t, .9), f, .18)) for t, g, f in n])
def clack(v, hard=1.): return mix(.14, (0, 1, ring(.14, [(560 + 45 * v, .012, 1), (1240 + 80 * v, .009, .85), (2480 + 130 * v, .005, .5), (4100, .0025, .3 * hard)])), (0, .55, thump(.1, 240, 120, .014)), (0, .3 * hard, n1(high(noise(.03), 3000)) * decay(.03, .002)))      # one checker on another, or on the board
def slide(d, up=1): return n1(band(noise(d), [(0, 1300), (d, 1300 + 900 * up)], .8)) * curve(d, (0, 0), (d * .3, 1), (d, .2))
def set_down(v): return room(mix(.3, (0, .13, slide(.09)), (.085, 1, clack(v)), (.125, .2, clack(v + 2, .3))), .1, .1, 3500)
def take(v): return room(mix(.42, (0, .5, clack(v + 4, .5)), (.1, 1, clack(v, 1.5)), (.17, .4, clack(v + 3)), (.215, .22, clack(v + 5, .4)), (.245, .12, clack(v + 6, .3))), .12, .13, 4000)      # up, over, down, and the taken one rattles off
def lift(): return mix(.1, (0, .8, slide(.06)), (0, .5, ring(.05, [(900, .005, 1)])))
def crown(): return room(mix(1.3, (0, .8, clack(1)), (.12, 1, clack(4)), *[(.22 + i * .08, .4, tone(.8, f, .2)) for i, f in enumerate((784, 988, 1175, 1568))]), .25, .22)      # a second checker on top
def key(d, f, t=.3): return ring(d, [(f, t, 1), (f * 2.003, t * .7, .5), (f * 3.01, t * .45, .3), (f * 4.03, t * .3, .16), (f * 1.006, t, .7)], .002) + .1 * n1(high(noise(d), 2000)) * decay(d, .003)      # the porch piano
def keys(d, *n): return mix(d, *[(t, g, key(min(1.6, d - t), f, l)) for t, g, f, l in n])
def win(): return room(keys(2.8, *[(i * .11, .6, f, .2) for i, f in enumerate((392, 494, 587, 784, 587, 784, 988))], *[(.88, .5, f, .35) for f in (523, 659, 1047)], *[(1.1, .5, f, .35) for f in (440, 740, 1175)], *[(1.32, .6, f, .7) for f in (196, 392, 494, 784, 1568)]), .3, .22)
def lose(): return room(keys(2.6, *[(i * .3, .7, f, .4) for i, f in enumerate((587, 554, 523))], *[(.9, .6, f, .8) for f in (196, 247, 349, 494)]), .4, .25, 2500)
def draw(): return room(keys(1.8, *[(0, .6, f, .35) for f in (392, 494, 587)], *[(.36, .6, f, .6) for f in (262, 392, 523, 659)]), .3, .22, 3000)
def bad(): return low(saw(sweep(.2, (0, 150), (.2, 120))), 900) * curve(.2, (0, 0), (.01, 1), (.13, .8), (.2, 0))
def select(): return ring(.1, [(980, .014, 1), (1570, .01, .6)]) + .25 * n1(high(noise(.1), 1500)) * decay(.1, .004)
def start(): return room(mix(1.2, *[(.075 * i + .018 * (i * 7 % 4), .45 + .12 * (i * 5 % 4), clack(i * 3 % 6, .8)) for i in range(12)]), .13, .14, 3500)      # twelve set out
def hint(): return room(keys(1., (0, .5, 1175, .15), (.07, .5, 1319, .15), (.14, .6, 1568, .3)), .3, .22)
def turn(): return room(mix(1., (0, .5, clack(2)), (.05, .7, key(.5, 659, .16)), (.19, .8, key(.7, 880, .26))), .22, .18)
two_ = lambda f: [lambda: f(0), lambda: f(1)]
three = lambda f: [lambda: f(0), lambda: f(1), lambda: f(2)]
# id: (loudness, [the versions of it])
S = {'MOVE': (-19, three(set_down)), 'TAKE': (-18, two_(take)), 'PICK': (-31, [lift]), 'CROWN': (-19, [crown]), 
     'WIN': (-18, [win]), 'LOSE': (-20, [lose]), 'DRAW': (-20, [draw]), 'BAD': (-26, [bad]), 'SELECT': (-28, [select]), 'START': (-21, [start]), 'HINT': (-23, [hint]), 'TURN': (-20, [turn])}
def finish(x, db):
    """trim the silence, set how loud the loudest quarter second is, and round off the peaks"""
    x = x - x.mean(); k = np.nonzero(np.abs(x) > np.abs(x).max() * .003)[0]; x = x[max(0, k[0] - 16):k[-1] + 1].copy(); n = min(len(x), 320); x[-n:] *= np.linspace(1, 0, n); w = SR // 4; p = np.convolve(high(x, 60) ** 2, np.ones(w) / w); x = x * 10 ** (db / 20) / np.sqrt(p.max()); a = np.abs(x); return np.where(a > .6, np.sign(x) * (.6 + .36 * np.tanh((a - .6) / .36)), x)
def pack(x):
    with tempfile.TemporaryDirectory() as t:
        p = subprocess.run(['ffmpeg', '-v', 'error', '-f', 's16le', '-ar', str(SR), '-ac', '1', '-i', '-', '-c:a', 'adpcm_ima_wav', '-block_size', '512', '-bitexact', '-map_metadata', '-1', '-y', t + '/a.wav'], input=(np.clip(x, -1, 1) * 32767).astype('<i2').tobytes(), check=True); return open(t + '/a.wav', 'rb').read()
def main():
    out = ['/* ANetCHECKERS -- the sound effects.  Generated by tools/make_sounds.py: do not edit. */', '#include "sound_ids.h"', '']; tab = []; first = []; total = 0
    for name, (db, vs) in S.items():
        first.append((len(tab), len(vs)))
        for i, f in enumerate(vs):
            rng.seed(sum(name.encode()) * 7 + i); x = finish(f(), db); z = pack(x); total += len(z); ident = '%s%d' % (name.lower(), i)
            if '--wav' in sys.argv: d = pathlib.Path(sys.argv[sys.argv.index('--wav') + 1]); d.mkdir(parents=True, exist_ok=True); (d / (ident + '.wav')).write_bytes(z)
            sp = np.abs(np.fft.rfft(x)) ** 2; fr = np.fft.rfftfreq(len(x), 1 / SR); print('%-9s %.2fs peak %.2f center %5d Hz %6d bytes' % (ident, len(x) / SR, np.abs(x).max(), (sp * fr).sum() / sp.sum(), len(z)))
            out.append('static const unsigned char %s[] = {' % ident); out += [','.join(map(str, z[j:j + 32])) + ',' for j in range(0, len(z), 32)]; out.append('};'); tab.append('    { "anetcheckers-%s-%s.wav", %s, %d },' % (ident, hashlib.sha256(z).hexdigest()[:8], ident, len(z)))
    out += ['const SoundFile g_sound_files[SOUND_FILES] = {'] + tab + ['};', '/* first file, how many versions */', 'const unsigned char g_sound_of[SFX_COUNT][2] = { %s };' % ', '.join('{ %d, %d }' % f for f in first), '']; (ROOT / 'src/sound_data.c').write_text('\n'.join(out))
    (ROOT / 'src/sound_ids.h').write_text('\n'.join(['/* ANetCHECKERS -- the sound effects.  Generated by tools/make_sounds.py: do not edit. */', '#ifndef AK_SOUND_IDS_H', '#define AK_SOUND_IDS_H', 'enum {'] + ['    SFX_%s,' % n for n in S] + ['    SFX_COUNT', '};', '#define SOUND_FILES %d' % len(tab), 'typedef struct { const char *file; const unsigned char *data; unsigned size; } SoundFile;', 'extern const SoundFile g_sound_files[SOUND_FILES];', 'extern const unsigned char g_sound_of[SFX_COUNT][2];', '#endif', '']))
    print('%d sounds, %d files, %d KB' % (len(S), len(tab), total // 1024))
if __name__ == '__main__': main()
