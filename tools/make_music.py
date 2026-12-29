#!/usr/bin/env python3
"""ANetCHECKERS soundtrack: original pieces, written as notation here and
turned into Standard MIDI Files (format 1) embedded in src/music_data.c.
SyncTERM 2.0 plays them through its MIDI synth, looping each track.

    python3 tools/make_music.py          (rewrites src/music_data.c)
    python3 tools/make_music.py --mid D  (also writes the .mid files to D, to listen)

Notation: "D5/2" = note D octave 5 for 2 eighths; "r/2" a rest; chords are
lists. Octave 4 starts at middle C (MIDI 60).  Every bar is checked to add up
to eight eighths."""
import sys, os


PPQ = 96
EIGHTH = PPQ // 2
NOTES = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}


def pitch(n):
    base = NOTES[n[0]]
    i = 1
    while n[i] in '#b':
        base += 1 if n[i] == '#' else -1
        i += 1
    return 12 * (int(n[i:]) + 1) + base


def parse(seq):
    """'D5/2 E5/1 r/1 [D4,F#4,A4]/8' -> [(pitches, eighths)]"""
    out = []
    for tok in seq.split():
        what, dur = tok.split('/')
        if what == 'r':
            out.append(([], float(dur)))
        elif what.startswith('['):
            out.append(([pitch(p) for p in what[1:-1].split(',')], float(dur)))
        else:
            out.append(([pitch(what)], float(dur)))
    return out


def vlq(v):
    b = [v & 0x7F]
    v >>= 7
    while v:
        b.insert(0, (v & 0x7F) | 0x80)
        v >>= 7
    return bytes(b)


def track(events):
    """events: (tick, priority, bytes) -> MTrk chunk"""
    events.sort(key=lambda e: (e[0], e[1]))
    data, now = b'', 0
    for t, _, ev in events:
        data += vlq(t - now) + ev
        now = t
    data += vlq(0) + b'\xff\x2f\x00'
    return b'MTrk' + len(data).to_bytes(4, 'big') + data


def voice(seq, ch, program, vel, gate=0.9, repeat=1):
    ev = [(0, 0, bytes([0xC0 | ch, program]))]
    t = 0
    for _ in range(repeat):
        for ps, d in parse(seq):
            length = int(d * EIGHTH)
            for p in ps:
                ev.append((t, 2, bytes([0x90 | ch, p, vel])))
                ev.append((t + max(1, int(length * gate)), 1, bytes([0x80 | ch, p, 0])))
            t += length
    return ev, t


def drums(pattern, bars, vel=90):
    """pattern: {note: 'x...x...'} one char per sixteenth, 16 per bar"""
    ev, s = [], PPQ // 4
    for bar in range(bars):
        for note, pat in pattern.items():
            for i, c in enumerate(pat):
                if c in 'xX':
                    t = (bar * 16 + i) * s
                    v = vel if c == 'x' else min(127, vel + 25)
                    ev.append((t, 2, bytes([0x99, note, v])))
                    ev.append((t + s // 2, 1, bytes([0x89, note, 0])))
    return ev


def song(bpm, parts, length):
    tempo = int(60_000_000 / bpm)
    head = [(0, 0, b'\xff\x51\x03' + tempo.to_bytes(3, 'big')), (0, 0, b'\xff\x58\x04\x04\x02\x18\x08')]
    chunks = [track(head)] + [track(p) for p in parts]
    # a silent marker at the very end so every loop is exactly `length` long
    chunks.append(track([(length, 0, b'\xff\x06\x03end')]))
    return b'MThd' + (6).to_bytes(4, 'big') + (1).to_bytes(2, 'big') + len(chunks).to_bytes(2, 'big') + PPQ.to_bytes(2, 'big') + b''.join(chunks)


def arps(chords, pattern):
    """each chord (list of note names) spread as eighths by index pattern"""
    out = []
    for ch in chords:
        for i in pattern:
            out.append(ch[i] + '/1')
    return ' '.join(out)



def bars(seq, n):
    """check a line adds up to n bars of 8 eighths"""
    total = sum(d for _, d in parse(seq))
    if abs(total - n * 8) > 1e-6: sys.exit('a part is %g eighths long, not %d' % (total, n * 8))
    return seq


def chord_line(chords, pattern):
    """a chord per bar, played in the rhythm `pattern` ('x/1 x/1 r/1 ...')"""
    out = []
    for c in chords:
        out.append(' '.join(('[%s]/%s' % (c, d)) if w == 'x' else 'r/%s' % d for w, d in (t.split('/') for t in pattern.split())))
    return ' '.join(out)


def bassline(roots, pattern):
    """per bar: each step is 'r' (root), 'o' (octave up), 'f' (fifth) or '-' (rest), an eighth each"""
    up = lambda n, k: n[:-1] + str(int(n[-1]) + k)
    fifth = {'C': 'G', 'D': 'A', 'E': 'B', 'F': 'C', 'G': 'D', 'A': 'E', 'B': 'F#'}
    out = []
    for r in roots:
        name = r[:-1]; octv = int(r[-1])
        f = fifth[name[0]] + ('b' if name.endswith('b') and name[0] != 'B' else '')
        f = {'Bb': 'F', 'Ab': 'Eb', 'Db': 'Ab', 'Eb': 'Bb'}.get(name, f)
        if name == 'B': f = 'F#'
        if name.endswith('#'): f = {'C#': 'G#', 'F#': 'C#', 'G#': 'D#'}[name]
        fo = octv + (1 if 'CDEFGAB'.index(f[0]) < 'CDEFGAB'.index(name[0]) else 0)
        for s in pattern:
            out.append({'r': r + '/1', 'o': up(r, 1) + '/1', 'f': '%s%d/1' % (f, fo), '-': 'r/1'}[s])
    return ' '.join(out)


def pads(chords): return bars(' '.join('[%s]/8' % c for c in chords), len(chords))
def roots(chords, down=1):
    out = []
    for c in chords: n = c.split(',')[0]; out.append(n[:-1] + str(int(n[-1]) - down))
    return out
def timp(notes, pattern): return ' '.join((n + '/1') if s == 'x' else 'r/1' for n in notes for s in pattern)


def oompah(rt, chords):
    """bass, chord, fifth, chord: the left hand of a rag, two parts"""
    a, b = [], []
    for r, c in zip(rt, chords):
        f = bassline([r], 'rf').split()[1].split('/')[0]
        a.append('%s/2 r/2 %s/2 r/2' % (r, f)); b.append('r/2 [%s]/2 r/2 [%s]/2' % (c, c))
    return ' '.join(a), ' '.join(b)


# ---------------------------------------------------------------- menu
# "Front Porch Rag" -- G major, 150 bpm, 32 bars: an upright piano that has been outside for years.
def menu():
    CH = {'G2': 'G3,B3,D4', 'C3': 'G3,C4,E4', 'D3': 'F#3,C4,D4', 'A2': 'G3,A3,C#4', 'E3': 'G#3,B3,D4', 'B2': 'A3,B3,D#4', 'Em': 'G3,B3,E4'}
    r = 'G2 G2 C3 G2 A2 A2 D3 D3 G2 G2 C3 G2 A2 D3 G2 D3  C3 C3 G2 G2 D3 D3 G2 E3 C3 C3 G2 E3 A2 D3 G2 D3'.split()
    a = ('B4/1 D5/2 B4/1 G5/2 D5/2 ' 'B4/1 D5/2 G5/1 B5/4 ' 'A5/1 G5/2 E5/1 C5/2 E5/2 ' 'D5/1 B4/2 G4/1 D5/4 ' 'C#5/1 E5/2 C#5/1 A5/2 G5/2 ' 'E5/1 C#5/2 E5/1 G5/4 ' 'F#5/1 A5/2 F#5/1 D5/2 C5/2 ' 'A4/1 B4/1 C5/1 C#5/1 D5/4 '
         'B4/1 D5/2 B4/1 G5/2 D5/2 ' 'B4/1 D5/2 G5/1 B5/4 ' 'C6/1 B5/2 A5/1 G5/2 E5/2 ' 'D5/1 G5/2 B5/1 G5/4 ' 'A5/1 G5/2 E5/1 C#5/2 G5/2 ' 'F#5/1 E5/2 D5/1 C5/2 A4/2 ' 'G4/1 B4/2 D5/1 G5/4 ' 'r/2 D5/1 C#5/1 D5/1 E5/1 F#5/2 ')
    b = ('G5/3 E5/1 C5/2 E5/2 ' 'G5/1 A5/2 G5/1 E5/4 ' 'D5/3 B4/1 G4/2 B4/2 ' 'D5/1 E5/2 D5/1 B4/4 ' 'C5/1 D5/2 F#5/1 A5/2 F#5/2 ' 'C6/1 A5/2 F#5/1 D5/4 ' 'B5/1 G5/2 D5/1 B4/2 D5/2 ' 'E5/1 D5/2 B4/1 G#4/4 '
         'G5/3 E5/1 C5/2 E5/2 ' 'G5/1 A5/2 C6/1 E6/4 ' 'D6/1 B5/2 G5/1 D5/2 B4/2 ' 'E5/1 G#5/2 B5/1 D6/4 ' 'C#6/1 A5/2 G5/1 E5/2 C#5/2 ' 'D5/1 F#5/2 A5/1 C6/2 A5/2 ' 'G5/2 B5/2 G5/2 r/2 ' 'r/4 D5/1 C5/1 A4/2')
    lo, up = oompah(r, [CH[x] for x in r])
    return song(150, [voice(bars(a + b, 32), 0, 3, 78, .8)[0], voice(bars(up, 32), 1, 3, 44, .5)[0], voice(bars(lo, 32), 2, 3, 60, .7)[0], voice(bars(lo, 32), 3, 32, 46, .6)[0],
                      drums({42: '....x.......x...', 37: '............x.x.'}, 32, 30)], 32 * 8 * EIGHTH), 32, 150


# ---------------------------------------------------------------- think
# "Slow Afternoon" -- C major, 70 bpm, 16 bars: a guitar on the steps, a harmonica down the road.
def think():
    r = ['C3', 'G2', 'A2', 'F2', 'C3', 'F2', 'D3', 'G2', 'A2', 'E2', 'F2', 'C3', 'F2', 'G2', 'C3', 'G2']
    ch = {'C3': 'G3,C4,E4,G4', 'G2': 'G3,B3,D4,G4', 'A2': 'A3,C4,E4,A4', 'F2': 'A3,C4,F4,A4', 'D3': 'A3,D4,F4,A4', 'E2': 'G3,B3,E4,G4'}
    mel = bars('r/4 E5/2 G5/2 ' 'D5/6 r/2 ' 'C5/3 D5/1 E5/4 ' 'C5/2 A4/6 ' 'r/2 G4/2 C5/2 E5/2 ' 'F5/3 E5/1 C5/4 ' 'D5/2 F5/2 A4/4 ' 'B4/6 r/2 '
               'C5/2 E5/2 A5/4 ' 'G5/3 E5/1 B4/4 ' 'A4/2 C5/2 F5/4 ' 'E5/6 r/2 ' 'F5/2 E5/2 C5/2 A4/2 ' 'G4/2 B4/2 D5/4 ' 'C5/6 r/2 ' 'r/8', 16)
    return song(70, [voice(mel, 0, 22, 34, .95)[0], voice(bars(arps([ch[x].split(',') for x in r], [0, 2, 1, 3, 0, 2, 1, 2]), 16), 1, 25, 46, 1.)[0], voice(bars(' '.join('%s/4 %s/4' % (x, x) for x in r), 16), 2, 32, 46, .9)[0]], 16 * 8 * EIGHTH), 16, 70


# ---------------------------------------------------------------- puzzle
# "Give One, Take Two" -- A minor, 116 bpm, 16 bars: a clarinet on tiptoe.
def puzzle():
    r = ['A2', 'A2', 'D3', 'A2', 'E2', 'E2', 'A2', 'E2', 'C3', 'G2', 'D3', 'A2', 'F2', 'E2', 'A2', 'E2']
    ch = {'A2': 'A3,C4,E4', 'D3': 'A3,D4,F4', 'E2': 'G#3,B3,E4', 'C3': 'G3,C4,E4', 'G2': 'G3,B3,D4', 'F2': 'A3,C4,F4'}
    mel = bars('A4/1 r/1 C5/1 r/1 E5/1 D#5/1 E5/2 ' 'r/2 A5/1 r/1 E5/4 ' 'D5/1 r/1 F5/1 r/1 A5/1 G#5/1 A5/2 ' 'E5/1 C5/1 A4/2 r/4 ' 'B4/1 r/1 E5/1 r/1 G#5/1 F5/1 E5/2 ' 'r/2 D5/1 r/1 B4/4 ' 'C5/1 B4/1 A4/1 r/1 C5/1 E5/1 A5/2 ' 'G#5/2 E5/2 r/4 '
               'G5/1 r/1 E5/1 r/1 C5/1 D5/1 E5/2 ' 'D5/1 r/1 B4/1 r/1 G4/4 ' 'F5/1 r/1 D5/1 r/1 A4/1 C5/1 D5/2 ' 'E5/1 D5/1 C5/2 A4/4 ' 'A5/1 F5/1 C5/1 A4/1 F5/2 C5/2 ' 'B4/1 D5/1 G#5/2 E5/4 ' 'A5/1 r/1 E5/1 r/1 A4/4 ' 'r/8', 16)
    lo, up = oompah(r, [ch[x] for x in r])
    return song(116, [voice(mel, 0, 71, 66, .7)[0], voice(bars(up, 16), 1, 45, 44, .35)[0], voice(bars(lo, 16), 2, 32, 62, .5)[0],
                      drums({76: 'x.......x.......', 77: '....x.......x...'}, 16, 34)], 16 * 8 * EIGHTH), 16, 116


def main():
    import hashlib
    songs = []
    for f in (menu, think, puzzle):        # in the order of MUS_* in src/snd.h
        d, n, bpm = f()
        # the name carries a hash of the notes: SyncTERM keeps the file in its
        # cache for the BBS, and a changed tune must not be mistaken for the old one
        songs.append(('MUSIC_' + f.__name__.upper(), 'anetcheckers-%s-%s.mid' % (f.__name__, hashlib.sha256(d).hexdigest()[:8]), d, n * 4 * 60000 // bpm))
    here = os.path.dirname(os.path.abspath(__file__))
    out = ['/* Generated by tools/make_music.py -- do not edit.  Original compositions',
           ' * for ANetCHECKERS (Standard MIDI Files, format 1). */', '#include "music.h"', '']
    for sym, name, data, ms in songs:
        out.append('static const unsigned char %s[%d] = {' % (sym, len(data)))
        for i in range(0, len(data), 16):
            out.append('    ' + ','.join('0x%02x' % b for b in data[i:i + 16]) + ',')
        out.append('};')
    out.append('')
    out.append('static const MusicTrack TRACKS[] = {')
    for sym, name, data, ms in songs:
        out.append('    { "%s", %s, sizeof %s, %d },' % (name, sym, sym, ms))
    out.append('};')
    out.append('')
    out.append('const MusicTrack *music_track(int track)')
    out.append('{')
    out.append('    if (track < 1 || track > (int)(sizeof TRACKS / sizeof TRACKS[0])) return 0;')
    out.append('    return &TRACKS[track - 1];')
    out.append('}')
    with open(os.path.join(here, '..', 'src', 'music_data.c'), 'w') as f:
        f.write('\n'.join(out) + '\n')
    if '--mid' in sys.argv:
        d = sys.argv[sys.argv.index('--mid') + 1]
        os.makedirs(d, exist_ok=True)
        for sym, name, data, ms in songs:
            open(os.path.join(d, name), 'wb').write(data)
    for sym, name, data, ms in songs:
        print(name, len(data), 'bytes', ms, 'ms')


if __name__ == '__main__':
    main()
