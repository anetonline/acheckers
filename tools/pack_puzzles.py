#!/usr/bin/env python3
"""ANetCHECKERS -- puts what make_puzzles found into src/puzzles.c, three for each day.
   tools/pack_puzzles.py two.txt three.txt      (rerun it only for a new version: every BBS must have the same ones)"""
import random, sys, os
from collections import Counter
DAYS = 730
def rows(f):
    out, seen = [], set()
    for l in open(f):
        head, moves = l.rstrip('\n').split('|')
        n, gave, men, gain, board, side, _ = head.split(' ')
        key = min((board, side), (board[::-1].translate(str.maketrans('rRbB', 'bBrR')), 'b' if side == 'r' else 'r'))      # the same with the colors changed over
        if key in seen: continue
        seen.add(key); out.append((int(n), int(gave), int(men), board + ' ' + side + ' 0', moves))
    return out
rnd = random.Random(2026)
found = rows(sys.argv[1]) + rows(sys.argv[2])
two, three = [p for p in found if p[0] == 2], [p for p in found if p[0] > 2]
def pick(a, want):                          # the rarest shots first: the same moves come up as seldom as they can
    rnd.shuffle(a); used, got = Counter(), []
    level = 0
    while len(got) < want:
        level += 1; rest = []
        for p in a:
            if used[p[4]] < level and len(got) < want: used[p[4]] += 1; got.append(p)
            else: rest.append(p)
        if len(rest) == len(a): sys.exit('not enough: %d of %d' % (len(got), want))
        a = rest
    rnd.shuffle(got); print('the same moves come up at most', max(used.values()), 'times in', want); return got
two = pick(two, DAYS * 2); three = pick(three, DAYS)
two.sort(key=lambda p: p[2]); a, b = two[:DAYS], two[DAYS:]     # the emptier boards first
rnd.shuffle(a); rnd.shuffle(b)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../src/puzzles.c')
with open(out, 'w') as f:
    f.write('/* ANetCHECKERS -- made by tools/pack_puzzles.py: the Daily Challenge, two years of it. */\n#include "daily.h"\nconst char *const g_puzzle[PUZZLE_DAYS][PUZZLES] = {\n')
    for d in range(DAYS): f.write('    { ' + ', '.join('"%s|%s"' % (p[3], p[4]) for p in (a[d], b[d], three[d])) + ' },\n')
    f.write('};\n')
