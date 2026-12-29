#!/usr/bin/env python3
"""ANetCHECKERS -- all the art: writes src/hd_data.c and src/hd.h.

  python3 tools/make_art.py [--png DIR]          (--png: also save the pictures, to look at)

Needs a C compiler with OpenMP (tools/render.c draws the men and the board),
numpy, Pillow, DejaVu fonts and cjxl (libjxl-tools).

HD: one sheet of sprites and a few pictures for each size of character cell
SyncTERM's screen modes have, as JPEG XL (for SyncTERMs that decode it) and PPM
(for the rest), and a PBM mask: SyncTERM ignores a JXL's alpha.  PPM samples
are BT.709-encoded (SyncTERM decodes them so), the JXL is sRGB.
Half blocks: small men drawn by hand, and the pictures an eighth the size."""
import hashlib, pathlib, subprocess, sys, tempfile, zlib
from multiprocessing import Pool
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
ROOT = pathlib.Path(__file__).resolve().parent.parent
CELLS = [(8, 16), (9, 16), (8, 14), (8, 8)]; SHEET_W = 512; SQ = 42; FRAME = 16
KINDS = ['man', 'king']
def pam(b):
    i = b.index(b'ENDHDR\n') + 7; h = dict(l.split() for l in b[:i].decode().split('\n') if ' ' in l); return Image.fromarray(np.frombuffer(b[i:], np.uint8).reshape(int(h['HEIGHT']), int(h['WIDTH']), 4), 'RGBA')
def render(td, *a):
    subprocess.run([str(td / 'render'), *map(str, a), str(td / 'o.pam')], check=True); return pam((td / 'o.pam').read_bytes())
def bt709(a):
    v = np.arange(256) / 255.; l = np.where(v <= .04045, v / 12.92, ((v + .055) / 1.055) ** 2.4); t = np.where(l < .018, 4.5 * l, 1.099 * l ** .45 - .099); return np.clip(np.round(t * 255), 0, 255).astype(np.uint8)[a]
def cjxl(rgb, d):
    with tempfile.TemporaryDirectory() as td:
        p = pathlib.Path(td); Image.fromarray(rgb).save(p / 'a.png'); subprocess.run(['cjxl', str(p / 'a.png'), str(p / 'a.jxl'), '-d', str(d), '-e', '8', '--quiet'], check=True, capture_output=True); return (p / 'a.jxl').read_bytes()
def deflate(b): c = zlib.compressobj(9, zlib.DEFLATED, -15, 9); return c.compress(b) + c.flush()
def ppm(rgb): return b'P6\n%d %d\n255\n' % (rgb.shape[1], rgb.shape[0]) + bt709(rgb).tobytes()
def cstr(b):
    out = []
    for i in range(0, len(b), 96):
        r = b[i:i + 96]; t = []
        for k, c in enumerate(r):
            digit = k + 1 < len(r) and 48 <= r[k + 1] <= 57
            t.append(chr(c) if 32 <= c < 127 and c not in (34, 92, 63) else '\\%03o' % c if digit else '\\%o' % c)
        out.append('"' + ''.join(t) + '"')
    return '\n'.join(out)
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf'
# ---- the big versions, 4 pixels to a unit
def man(im):
    """a thin dark edge, so black shows on green"""
    a = im.getchannel('A'); wide = a.filter(ImageFilter.MaxFilter(7)); o = Image.new('RGBA', im.size, (26, 15, 10, 0)); o.putalpha(wide); o.alpha_composite(im); return o
def tinted(tile, rgb, k):
    a = np.asarray(tile.convert('RGB')).astype(float); l = a.mean(-1, keepdims=True) / 150; return Image.fromarray(np.clip(a * (1 - k) + np.array(rgb) * l * k, 0, 255).astype(np.uint8)).convert('RGBA')
def mark(f): im = Image.new('RGBA', (SQ * 4, SQ * 4), (0, 0, 0, 0)); f(ImageDraw.Draw(im)); return im
def dot(d): d.ellipse((63, 63, 105, 105), fill=(20, 44, 30, 255)); d.ellipse((66, 66, 102, 102), fill=(255, 214, 90, 255)); d.ellipse((72, 70, 88, 84), fill=(255, 246, 200, 255))
def corners(col, dark, w=13, l=46):
    def f(d):
        n = SQ * 4 - 1
        for c, e in ((dark, 4), (col, 0)):
            for x in (0, 1):
                for y in (0, 1):
                    X = (lambda v: n - v) if x else (lambda v: v); Y = (lambda v: n - v) if y else (lambda v: v)
                    for a in ((0, 0, l + e, w + e), (0, 0, w + e, l + e)): p = (X(a[0]), Y(a[1]), X(a[2]), Y(a[3])); d.rectangle((min(p[0], p[2]), min(p[1], p[3]), max(p[0], p[2]), max(p[1], p[3])), fill=c)
    return f
def labels(board, black):
    im = board.copy(); d = ImageDraw.Draw(im); f = ImageFont.truetype(FONT, 46)
    for i in range(8):
        k = 7 - i if black else i; c = (FRAME + SQ * i + SQ / 2) * 4
        for x, y, t in ((c, 32 - 4, 'abcdefgh'[k]), (c, 368 * 4 - 32 + 4, 'abcdefgh'[k]), (30 - 2, c, '87654321'[k]), (368 * 4 - 30 + 2, c, '87654321'[k])):
            d.text((x + 3, y + 3), t, font=f, anchor='mm', fill=(30, 12, 6)); d.text((x, y), t, font=f, anchor='mm', fill=(232, 200, 140))
    return im
def logo(im, y, size, text='ANetCHECKERS', sub=None):
    w, h = im.size; m = Image.new('L', (w, h)); f = ImageFont.truetype(FONT, size); ImageDraw.Draw(m).text((w / 2, y), text, font=f, anchor='mm', fill=255)
    a = np.asarray(m) / 255.; yy = np.clip((np.arange(h) - y) / size + .5, 0, 1)[:, None]; g = np.array([255, 236, 170]) * (1 - yy)[..., None] + np.array([168, 104, 34]) * yy[..., None]; g = g * (1 + .25 * (np.abs(yy - .48) < .02))[..., None]
    sh = np.asarray(m.filter(ImageFilter.GaussianBlur(size / 12))) / 255.; out = np.asarray(im.convert('RGB')).astype(float); glow = np.array([120, 70, 20]); out = out * (1 - .5 * sh[..., None]) + glow * .5 * sh[..., None]
    out = out * (1 - a[..., None]) + g * a[..., None]; im = Image.fromarray(np.clip(out, 0, 255).astype(np.uint8))
    if sub: ImageDraw.Draw(im).text((w / 2, y + size * .74), sub, font=ImageFont.truetype(FONT.replace('-Bold', ''), size // 4), anchor='mm', fill=(196, 160, 104))
    return im
# ---- the small versions
SMALL = dict(man=['.......', '..###..', '.#####.', '.+###+.', '..+++..'], king=['..o.o..', '..ooo..', '.#####.', '.+###+.', '..+++..'])
G = dict(A=['.###.', '#...#', '#####', '#...#', '#...#'], N=['#...#', '##..#', '#.#.#', '#..##', '#...#'], E=['#####', '#....', '####.', '#....', '#####'], T=['#####', '..#..', '..#..', '..#..', '..#..'], C=['.####', '#....', '#....', '#....', '.####'], H=['#...#', '#...#', '#####', '#...#', '#...#'], S=['.####', '#....', '.###.', '....#', '####.'], K=['#..##', '#.#..', '##...', '#.#..', '#..##'], R=['####.', '#...#', '####.', '#.#..', '#..##'])
def small_picture(end):
    """drawn for its size: checkers on a strip of board; end: red has won"""
    a = np.zeros((26, 80, 3)); y = np.arange(26)[:, None, None]; a[:] = np.array([50, 26, 18]) * (1 - y / 26) + np.array([84, 44, 30]) * (y / 26)
    for y in range(16, 26):
        for x in range(80):
            k = (y - 16) / 9; c = (x - 40) / (1 + .5 * k); a[y, x] = (228, 200, 140) if (int(np.floor(c / 8)) + (y > 20)) % 2 == 0 else (52, 116, 70)
    C = {'r': ((236, 64, 40), (255, 122, 92), (150, 30, 20)), 'b': ((58, 54, 62), (112, 106, 118), (22, 20, 24))}
    def disc(cx, y, side, king=False, w=13):                    # y: the bottom row
        top, rim, edge = C[side]
        for lay in range(2 if king else 1):
            b = y - lay * 2
            for j, n in ((0, w - 4), (-1, w), (-2, w)): a[b + j, cx - n // 2:cx + n // 2 + 1] = edge
            for j, n in ((-3, w), (-4, w), (-5, w - 4)): a[b + j, cx - n // 2:cx + n // 2 + 1] = top
            a[b - 5, cx - (w - 4) // 2:cx + (w - 4) // 2 + 1] = rim; a[b - 4, cx - w // 2] = a[b - 4, cx - w // 2 + 1] = rim
        if king:
            for j, r in enumerate(('#..#..#', '##.#.##', '#######')): 
                for i, c in enumerate(r):
                    if c == '#': a[y - 8 + j, cx - 3 + i] = (255, 214, 90)
    if end:
        for n in range(5): disc(66, 23 - n * 4, 'b')
        disc(49, 24, 'b'); disc(12, 23, 'r', True); disc(30, 21, 'r', True)
    else:
        disc(10, 24, 'r'); disc(25, 21, 'r', True); disc(41, 24, 'r'); disc(55, 21, 'b', True); disc(70, 24, 'b')
        for i, ch in enumerate('ANETCHECKERS'):
            for y, r in enumerate(G[ch]):
                for x, c in enumerate(r):
                    if c == '#': a[2 + y, 4 + i * 6 + x] = [(255, 232, 150), (255, 214, 90), (240, 184, 80), (214, 148, 56), (182, 112, 40)][y]
    return a.astype(np.uint8)
FLATS = dict(k=((22, 20, 24), 233, 0), d=((58, 54, 62), 238, 8), g=((112, 106, 118), 243, 7), r=((236, 64, 40), 196, 12), p=((255, 122, 92), 209, 12), e=((150, 30, 20), 88, 4), m=((228, 200, 140), 187, 7), f=((52, 116, 70), 65, 2), n=((56, 29, 20), 234, 0), w=((84, 44, 30), 52, 0), y=((255, 214, 90), 221, 14), o=((214, 148, 56), 172, 6))
def flat(a):
    P = np.array([v[0] for v in FLATS.values()], float); q = a.reshape(-1, 3).astype(float); l = lambda c: np.stack([c.mean(-1) * 1.4, (c[..., 0] - c[..., 2]) * .8, (c[..., 1] - (c[..., 0] + c[..., 2]) / 2) * .8], -1); return P[np.argmin(((l(q)[:, None] - l(P)[None]) ** 2).sum(-1), 1)].astype(np.uint8).reshape(a.shape)
def size(im, cell, w, h): return im.resize((max(1, round(w * cell[0] / 8)), max(1, round(h * cell[1] / 16))), Image.LANCZOS)
def main():
    png = pathlib.Path(sys.argv[sys.argv.index('--png') + 1]) if '--png' in sys.argv else None
    with tempfile.TemporaryDirectory() as t:
        td = pathlib.Path(t); subprocess.run(['cc', '-O3', '-march=native', '-ffast-math', '-fopenmp', '-o', str(td / 'render'), str(ROOT / 'tools/render.c'), '-lm'], check=True)
        men = [man(render(td, 'piece', k, c, SQ * 4)) for c in 'rb' for k in range(2)]; board = render(td, 'board', 1472, 1472).convert('RGB'); title = render(td, 'title', 1280, 416).convert('RGB'); scene = render(td, 'scene', 1280, 416).convert('RGB')
    sq = lambda c, r: board.crop(((FRAME + c * SQ) * 4, (FRAME + r * SQ) * 4, (FRAME + c * SQ + SQ) * 4, (FRAME + r * SQ + SQ) * 4)); dk = sq(3, 4)
    names = [('MEN' if not i else None, m) for i, m in enumerate(men)]
    for n, rgb, k in (('LAST', (176, 160, 60), .55), ('PICK', (110, 210, 110), .62)): names.append((n, tinted(dk, rgb, k)))
    names += [('DOT', mark(dot)), ('CAN', mark(corners((150, 232, 170, 255), (20, 44, 30, 255), 9, 34))), ('CURSOR', mark(corners((255, 226, 90, 255), (60, 36, 0, 255)))), ('HINT', mark(corners((90, 200, 255, 255), (8, 40, 70, 255))))]
    PICS = [('TITLE', logo(title, 74, 104, sub='Jump in, on your favorite BBS'), 640, 208), ('END', scene, 640, 208), ('BOARD', labels(board, 0), 368, 368), ('BOARDB', labels(board, 1), 368, 368)]
    if png: png.mkdir(parents=True, exist_ok=True); [p[1].save(png / (p[0].lower() + '.png')) for p in PICS]
    tag = lambda b: hashlib.sha256(b).hexdigest()[:10]; out = ['/* ANetCHECKERS -- the art.  Generated by tools/make_art.py: do not edit. */', '#include "hd.h"', '']; table = []; ptable = []
    for cell in CELLS:
        L = [np.asarray(size(im, cell, SQ, SQ)) for n, im in names]; w, h = L[0].shape[1], L[0].shape[0]; per = SHEET_W // w; rows = (len(L) + per - 1) // per
        rgb = np.zeros((rows * h, SHEET_W, 3), np.uint8); mask = np.zeros((rows * h, SHEET_W), bool); rect = []
        for i, a in enumerate(L): x, y = i % per * w, i // per * h; rgb[y:y + h, x:x + w] = a[..., :3]; mask[y:y + h, x:x + w] = a[..., 3] >= 128; rect.append((x, y, w, h))
        k = '%dX%d' % cell; P = ppm(rgb); z = deflate(P); J = cjxl(rgb, .5); B = b'P4\n%d %d\n' % (SHEET_W, rows * h) + np.packbits(mask, 1).tobytes()
        out.append('static const HdRect RECT%s[HD_COUNT] = {\n%s\n};' % (k, ',\n'.join('    { %d, %d, %d, %d }' % r for r in rect)))
        for n, v in (('PPMZ', z), ('PBM', B), ('JXL', J)): out.append('static const unsigned char %s%s[] =\n%s;' % (n, k, cstr(v)))
        table.append('    { %d, %d, RECT%s, "anetcheckers-%s.ppm", "anetcheckers-%s.pbm", "anetcheckers-%s.jxl", PPMZ%s, PBM%s, JXL%s, %d, %d, %d, %d }' % (*cell, k, tag(P), tag(B), tag(J), k, k, k, len(z), len(P), len(B), len(J))); row = []
        for n, im, pw, ph in PICS:
            pic = np.asarray(size(im, cell, pw, ph)); j = cjxl(pic, 1.0); q = ppm(pic); z2 = deflate(q)
            out.append('static const unsigned char P%s%s[] =\n%s;\nstatic const unsigned char J%s%s[] =\n%s;' % (n, k, cstr(z2), n, k, cstr(j))); row.append('{ "anetcheckers-%s.ppm", "anetcheckers-%s.jxl", P%s%s, J%s%s, %d, %d, %d, %d, %d }' % (tag(q), tag(j), n, k, n, k, len(z2), len(q), len(j), pic.shape[1], pic.shape[0]))
        ptable.append('    { ' + ',\n      '.join(row) + ' }'); print('%s: sheet %dx%d PPM %d (packed %d) JXL %d; pictures JXL %s' % (k, SHEET_W, rows * h, len(P), len(z), len(J), [r.split(', ')[-3] for r in row]))
        if png: v = rgb.copy(); v[~mask] = (90, 0, 90); Image.fromarray(v).save(png / ('sheet%s.png' % k))
    out.append('const char *const g_small[2][5] = {\n%s\n};' % ',\n'.join('    { %s }' % ', '.join('"%s"' % r for r in SMALL[k]) for k in KINDS)); rgbs = lambda a: [0x1000000 | int(c[0]) << 16 | int(c[1]) << 8 | int(c[2]) for c in a.reshape(-1, 3)]
    for n, im, w in (('TITLE', PICS[0][1], 1), ('END', scene, 0)):
        a = small_picture(not w)
        for m, v in (('LO', rgbs(a)), ('FLAT', rgbs(flat(a)))): out += ['static const unsigned %s_%s[] = {' % (m, n)] + [','.join(map(str, v[i:i + 16])) + ',' for i in range(0, len(v), 16)] + ['};']
        if png: Image.fromarray(np.vstack([a, flat(a)])).resize((960, 624), Image.NEAREST).save(png / ('small%s.png' % n.lower()))
    out += ['const LoArt g_lo_picture[PIC_COUNT] = { { 80, 26, LO_TITLE, FLAT_TITLE }, { 80, 26, LO_END, FLAT_END }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };', 'const Twin g_twin[TWINS] = {', ',\n'.join('    { %d, %d, %d }' % (0x1000000 | c[0] << 16 | c[1] << 8 | c[2], x, d) for c, x, d in FLATS.values()), '};', 'const HdSheet g_hd_sheets[HD_SHEETS] = {', ',\n'.join(table), '};', 'const HdPicture g_hd_picture[HD_SHEETS][PIC_COUNT] = {', ',\n'.join(ptable), '};', 'const HdSheet *g_hds = &g_hd_sheets[0];', '']; (ROOT / 'src/hd_data.c').write_text('\n'.join(out))
    (ROOT / 'src/hd.h').write_text('\n'.join(['/* ANetCHECKERS -- the art (src/hd_data.c).  Generated by tools/make_art.py: do not edit. */', '#ifndef AK_HD_H', '#define AK_HD_H', '', 'typedef struct { short x, y, w, h; } HdRect;', '', '/* MEN: man, king, red and then black; LAST, PICK: a dark square, tinted */', 'enum {'] + ['    HD_%s = %d,' % (n[0], i) for i, n in enumerate(names) if n[0]] + ['    HD_COUNT = %d' % len(names), '};', 'enum { %s, PIC_COUNT };' % ', '.join('PIC_' + p[0] for p in PICS), '#define SQ_UNITS %d                            /* a square, and the frame around the board: 1/8 of a column, 1/16 of a row */' % SQ, '#define FRAME_UNITS %d' % FRAME, '',
        '/* one sheet for each size of SyncTERM character cell */', 'typedef struct {', '    int cw, ch;                                    /* the cell in pixels */', '    const HdRect *rect;                            /* [HD_COUNT] */', '    const char *ppm_file, *pbm_file, *jxl_file;    /* the names in the cache */', '    const unsigned char *ppmz, *pbm, *jxl;         /* ppmz: deflated */', '    unsigned ppmz_size, ppm_size, pbm_size, jxl_size;', '} HdSheet;',
        'typedef struct { const char *ppm_file, *jxl_file; const unsigned char *ppmz, *jxl; unsigned ppmz_size, ppm_size, jxl_size; int w, h; } HdPicture;', 'typedef struct { int w, h; const unsigned *px, *flat; } LoArt;       /* half-block pixels: a Color; flat: for 256 and 16 colors */', 'typedef struct { unsigned rgb; unsigned char x256, dos; } Twin;       /* hand-picked colors */', '#define TWINS %d' % len(FLATS), 'extern const Twin g_twin[TWINS];', '#define HD_SHEETS %d' % len(CELLS), 'extern const HdSheet g_hd_sheets[HD_SHEETS];', 'extern const HdPicture g_hd_picture[HD_SHEETS][PIC_COUNT];', 'extern const HdSheet *g_hds;                           /* the one in use (caps.c) */', 'extern const LoArt g_lo_picture[PIC_COUNT];', "extern const char *const g_small[2][5];                /* the men in half blocks, 7 x 5: '#', in shadow '+', gold 'o' */", '', '#endif', '']))
if __name__ == '__main__': main()
