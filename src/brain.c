/* ANetCHECKERS -- the computer player.  See brain.h.
 *
 * Alpha-beta on 32-bit boards, one bit for each dark square (a1 c1 e1 g1 b2 ...):
 * deepening step by step, with a table of positions seen, killers and history,
 * and every exchange played out before a position is judged. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "brain.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static uint64_t ms_now(void) { return GetTickCount64(); }
#else
#include <time.h>
static uint64_t ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }
#endif

#define INF 32000
#define MAX_PLY 96
#define MAX_MOVES 48
#define TT_BITS 19
typedef struct { uint32_t p[2], k; int side; uint64_t key; int quiet; } Pos;        /* p: Red, Black; k: which are kings */
typedef struct { uint32_t caps; signed char from, to, crown; } Mv;
typedef struct { uint64_t key; int16_t score; int8_t depth, flag, from, to; } Slot;
enum { EXACT = 1, LOWER, UPPER };

static signed char NB[32][4], JP[32][4];                    /* the next square and the one after: up-left, up-right, down-left, down-right */
static uint64_t ZP[32][4], ZT;                              /* Red man, Red king, Black man, Black king */
static int s_ready;
static struct {
    Slot *tt;
    uint64_t end, path[MAX_PLY + 4], past[CK_MAX_HISTORY];
    int npast, stop, hist[2][32][32];
    long nodes;
    int (*poll)(void);
    Mv killer[MAX_PLY + 4][2];
} S;

static int sq64(int k) { return k / 4 * 8 + k % 4 * 2 + (k / 4 & 1); }
static void ready(void)
{
    static const char P[4] = { CK_RED_MAN, CK_RED_KING, CK_BLACK_MAN, CK_BLACK_KING };
    static const int DR[4] = { 1, 1, -1, -1 }, DF[4] = { -1, 1, -1, 1 };
    int k, d, n;
    if (s_ready) return;
    for (k = 0; k < 32; k++) {
        int r = k / 4, f = k % 4 * 2 + (r & 1);
        for (d = 0; d < 4; d++) for (n = 1; n <= 2; n++) {
            int rr = r + DR[d] * n, ff = f + DF[d] * n;
            (n == 1 ? NB : JP)[k][d] = (signed char)(rr < 0 || rr > 7 || ff < 0 || ff > 7 ? -1 : rr * 4 + ff / 2);
        }
        for (d = 0; d < 4; d++) ZP[k][d] = ck_z(sq64(k), P[d]);
    }
    ZT = ck_z(0, 0); s_ready = 1;
}
static void load(const CkGame *g, Pos *p)
{
    int k;
    memset(p, 0, sizeof *p);
    for (k = 0; k < 32; k++) {
        char c = g->sq[sq64(k)];
        if (!c) continue;
        p->p[c == CK_BLACK_MAN || c == CK_BLACK_KING] |= 1u << k;
        if (c == CK_RED_KING || c == CK_BLACK_KING) p->k |= 1u << k;
    }
    p->side = g->turn == CK_BLACK; p->key = ck_key(g); p->quiet = g->quiet_plies;
}

/* ---- moves ---- */
static int add(Mv *m, int n, int from, int to, uint32_t caps, int crown)
{
    int i;
    for (i = 0; i < n; i++) if (m[i].from == from && m[i].to == to && m[i].caps == caps) return n;      /* another way round to the same thing */
    if (n < MAX_MOVES) { m[n].from = (signed char)from; m[n].to = (signed char)to; m[n].caps = caps; m[n].crown = (signed char)crown; n++; }
    return n;
}
static int hop(const Pos *p, uint32_t empty, int from, int at, int king, uint32_t caps, Mv *m, int n)
{
    int d, any = 0, first = king ? 0 : p->side ? 2 : 0, last = king ? 4 : first + 2;
    uint32_t them = p->p[!p->side] & ~caps;
    for (d = first; d < last; d++) {
        int o = NB[at][d], t = JP[at][d];
        if (t < 0 || !(them >> o & 1) || !(empty >> t & 1)) continue;
        any = 1;
        if (!king && t / 4 == (p->side ? 0 : 7)) n = add(m, n, from, t, caps | 1u << o, 1);
        else n = hop(p, empty, from, t, king, caps | 1u << o, m, n);
    }
    if (!any && caps) n = add(m, n, from, at, caps, 0);
    return n;
}
static int moves(const Pos *p, Mv *m)
{
    uint32_t mine = p->p[p->side], empty = ~(p->p[0] | p->p[1]);
    int k, d, n = 0;
    for (k = 0; k < 32; k++) if (mine >> k & 1) n = hop(p, empty | 1u << k, k, k, p->k >> k & 1, 0, m, n);
    if (n) return n;
    for (k = 0; k < 32; k++) if (mine >> k & 1) {
        int king = p->k >> k & 1, first = king ? 0 : p->side ? 2 : 0, last = king ? 4 : first + 2;
        for (d = first; d < last; d++) { int t = NB[k][d]; if (t >= 0 && empty >> t & 1) n = add(m, n, k, t, 0, !king && t / 4 == (p->side ? 0 : 7)); }
    }
    return n;
}
static void make(Pos *p, const Mv *m)
{
    int s = p->side, king = p->k >> m->from & 1, k;
    uint32_t c = m->caps;
    p->key ^= ZP[(int)m->from][s * 2 + king] ^ ZP[(int)m->to][s * 2 + (king || m->crown)] ^ ZT;
    for (k = 0; c; k++, c >>= 1) if (c & 1) p->key ^= ZP[k][!s * 2 + (p->k >> k & 1)];
    p->p[s] = (p->p[s] & ~(1u << m->from)) | 1u << m->to;
    p->p[!s] &= ~m->caps; p->k &= ~(m->caps | 1u << m->from);
    if (king || m->crown) p->k |= 1u << m->to;
    p->quiet = king && !m->caps ? p->quiet + 1 : 0; p->side = !s;
}

/* ---- judging ---- */
static int bits(uint32_t v) { int n = 0; for (; v; v &= v - 1) n++; return n; }
static const signed char MID[32] = { 0,0,0,0, 1,2,2,1, 1,3,3,1, 1,4,4,2, 2,4,4,1, 1,3,3,1, 1,2,2,1, 0,0,0,0 };
static int judge(const Pos *p)                              /* for the side to move */
{
    int side, v[2] = { 0, 0 }, n[2], men[2], king[2], k, d;
    uint32_t empty = ~(p->p[0] | p->p[1]);
    for (side = 0; side < 2; side++) { n[side] = bits(p->p[side]); king[side] = bits(p->p[side] & p->k); men[side] = n[side] - king[side]; v[side] = men[side] * 100 + king[side] * 140; }
    for (side = 0; side < 2; side++) {
        uint32_t mine = p->p[side];
        int home = side ? 28 : 0, ahead = n[side] + king[side] > n[!side] + king[!side], few = n[0] + n[1] <= 10;
        for (k = 0; k < 32; k++) if (mine >> k & 1) {
            int r = side ? 7 - k / 4 : k / 4, free = 0, isking = p->k >> k & 1;
            for (d = isking ? 0 : side ? 2 : 0; d < (isking ? 4 : side ? 4 : 2); d++) if (NB[k][d] >= 0 && empty >> NB[k][d] & 1) free++;
            if (isking) {
                v[side] += MID[k] * 3 + free * 3;
                if (!free) v[side] -= 25;                   /* a king that can't move is hardly one */
                if (few && ahead) {                         /* go and get them */
                    int o, best = 9;
                    for (o = 0; o < 32; o++) if (p->p[!side] >> o & 1) {
                        int dr = abs(o / 4 - k / 4), df = abs(sq64(o) % 8 - sq64(k) % 8), dist = dr > df ? dr : df;
                        if (dist < best) best = dist;
                    }
                    v[side] -= best * 5;
                } else if (few && n[side] < n[!side] && (k == 0 || k == 4 || k == 27 || k == 31)) v[side] += k == 0 || k == 31 ? 4 : 0;
            } else {
                static const signed char ROW[8] = { 0, 1, 3, 6, 10, 16, 26, 0 };
                v[side] += ROW[r] + MID[k] * 2;
                if (r >= 4) {                               /* nobody in the way of a crown? */
                    int q, clear = 1;
                    for (q = 0; q < 32 && clear; q++) if (p->p[!side] >> q & 1 && (side ? q / 4 < k / 4 : q / 4 > k / 4) && abs(sq64(q) % 8 - sq64(k) % 8) <= abs(q / 4 - k / 4) + 1) clear = 0;
                    if (clear) v[side] += 8 * (r - 2);
                }
            }
        }
        if (men[!side] && !king[!side]) {                   /* the men at home keep crowns away: the bridge best of all */
            int a = side ? home + 3 - 1 : 0, b = side ? home + 3 - 3 + 1 : 2, h = 0;
            for (k = home; k < home + 4; k++) if (mine >> k & 1 && !(p->k >> k & 1)) h++;
            v[side] += h * 7;
            if (mine >> (side ? home + 1 : a) & 1 && mine >> (side ? home + 3 : b) & 1) v[side] += 6;
            (void)b;
        }
    }
    d = v[0] - v[1];
    { int m = (men[0] * 100 + king[0] * 140) - (men[1] * 100 + king[1] * 140), all = n[0] + n[1]; if (m) d += m * (24 - all) / 60; }     /* ahead: trade down */
    d += p->side ? -3 : 3;
    return p->side ? -d : d;
}
int brain_eval(const CkGame *g) { Pos p; ready(); load(g, &p); return judge(&p); }

/* ---- looking ahead ---- */
static int dive(const Pos *p, int depth, int a, int b, int ply, Mv *best)
{
    Mv m[MAX_MOVES];
    int n, i, j, val[MAX_MOVES], top = -INF, a0 = a, at = 0;
    Slot *e = &S.tt[p->key >> (64 - TT_BITS)];
    if (!(++S.nodes & 1023) && (ms_now() > S.end || (S.poll && S.poll()))) S.stop = 1;
    if (S.stop) return 0;
    if (ply) {
        if (p->quiet >= CK_DRAW_PLIES) return 0;
        for (i = ply - 2; i >= 0 && i >= ply - p->quiet; i -= 2) if (S.path[i] == p->key) return 0;
        if (p->quiet >= ply) for (i = 0; i < S.npast; i++) if (S.past[i] == p->key) return 0;       /* it was on the board before */
    }
    S.path[ply] = p->key;
    n = moves(p, m);
    if (!n) return -BRAIN_WIN + ply;
    if (ply >= MAX_PLY || (depth <= 0 && !m[0].caps)) return judge(p);
    if (depth < 0) depth = 0;
    if (ply && e->key == p->key && e->depth >= depth) {
        int s = e->score;
        if (s > BRAIN_WIN - 500) s -= ply; else if (s < -BRAIN_WIN + 500) s += ply;
        if (e->flag == EXACT || (e->flag == LOWER && s >= b) || (e->flag == UPPER && s <= a)) return s;
    }
    for (i = 0; i < n; i++) {
        val[i] = S.hist[p->side][(int)m[i].from][(int)m[i].to];
        if (m[i].caps) val[i] = 1 << 24 | bits(m[i].caps) << 16;
        else if (m[i].crown) val[i] = 1 << 24;
        for (j = 0; j < 2; j++) if (S.killer[ply][j].from == m[i].from && S.killer[ply][j].to == m[i].to && !m[i].caps) val[i] = (1 << 23) - j;
        if (e->key == p->key && e->from == m[i].from && e->to == m[i].to) val[i] = 1 << 28;
    }
    for (i = 0; i < n; i++) {
        Pos q = *p;
        int s, k = i;
        for (j = i + 1; j < n; j++) if (val[j] > val[k]) k = j;
        if (k != i) { Mv t = m[i]; int v = val[i]; m[i] = m[k]; val[i] = val[k]; m[k] = t; val[k] = v; }
        make(&q, &m[i]);
        j = n == 1 && depth > 0 ? depth : depth - 1;        /* a forced reply costs nothing */
        if (i == 0) s = -dive(&q, j, -b, -a, ply + 1, NULL);
        else {
            int less = depth >= 4 && i >= 4 && !m[i].caps && !m[i].crown ? 1 : 0;
            s = -dive(&q, j - less, -a - 1, -a, ply + 1, NULL);
            if (s > a && (less || s < b) && !S.stop) s = -dive(&q, j, -b, -a, ply + 1, NULL);
        }
        if (S.stop) { if (best && !ply && top > -INF) *best = m[at]; return top; }
        if (s > top) { top = s; at = i; if (best) *best = m[i]; }
        if (s > a) a = s;
        if (a >= b) {
            if (!m[i].caps) {
                if (S.killer[ply][0].from != m[i].from || S.killer[ply][0].to != m[i].to) { S.killer[ply][1] = S.killer[ply][0]; S.killer[ply][0] = m[i]; }
                S.hist[p->side][(int)m[i].from][(int)m[i].to] += depth * depth;
                if (S.hist[p->side][(int)m[i].from][(int)m[i].to] > 1 << 20) { int x, y; for (x = 0; x < 32; x++) for (y = 0; y < 32; y++) S.hist[p->side][x][y] /= 2; }
            }
            break;
        }
    }
    e->key = p->key; e->depth = (int8_t)depth; e->flag = top <= a0 ? UPPER : top >= b ? LOWER : EXACT; e->from = m[at].from; e->to = m[at].to;
    e->score = (int16_t)(top > BRAIN_WIN - 500 ? top + ply : top < -BRAIN_WIN + 500 ? top - ply : top);
    return top;
}
static int same(const CkMove *c, const Mv *m)               /* the rules' word for our move */
{
    uint32_t caps = 0;
    int i;
#define K32(sq) ((sq) / 8 * 4 + (sq) % 8 / 2)
    if (K32(c->from) != m->from || K32(c->path[c->n_path - 1]) != m->to) return 0;
    for (i = 0; i < c->n_caps; i++) caps |= 1u << K32(c->caps[i]);
    return caps == m->caps;
}
int brain_move(const CkGame *g, int level, unsigned seed, int max_ms, int (*poll)(void), CkMove *out, BrainNote *note)
{
    static const int DEPTH[BRAIN_LEVELS] = { 1, 2, 4, 7, 11, 60 }, SLIP[BRAIN_LEVELS] = { 40, 15, 0, 0, 0, 0 }, LOOSE[BRAIN_LEVELS] = { 40, 20, 8, 3, 0, 0 };
    CkMove c[CK_MAX_MOVES];
    Mv m[MAX_MOVES], best;
    Pos p, q;
    int n = ck_moves(g, c, CK_MAX_MOVES), i, k, d, score = 0, sc[MAX_MOVES];
    uint32_t r = seed * 2654435761u ^ 0x9e3779b9u;
#define RND() (r ^= r << 13, r ^= r >> 17, r ^= r << 5, r >> 4)
    if (note) memset(note, 0, sizeof *note);
    if (!n) return 0;
    *out = c[0];
    if (n == 1) return 1;
    if (level < 0) level = 0;
    if (level >= BRAIN_LEVELS) level = BRAIN_LEVELS - 1;
    ready(); load(g, &p);
    if (!r) r = 1;
    if ((int)(RND() % 100) < SLIP[level]) { *out = c[RND() % (unsigned)n]; return 1; }
    if (!S.tt && !(S.tt = calloc((size_t)1 << TT_BITS, sizeof *S.tt))) return 1;
    memset(S.hist, 0, sizeof S.hist); memset(S.killer, -1, sizeof S.killer);
    S.nodes = 0; S.stop = 0; S.poll = poll; S.end = ms_now() + (uint64_t)(max_ms < 20 ? 20 : max_ms);
    S.npast = 0; for (i = 0; i < g->n_rep - 1; i++) S.past[S.npast++] = g->rep[i];
    n = moves(&p, m); best = m[0];
    if (LOOSE[level]) {                                     /* one of the good ones, not always the same */
        int top = -INF, ok = 0;
        memset(S.tt, 0, ((size_t)1 << TT_BITS) * sizeof *S.tt);
        for (i = 0; i < n; i++) { q = p; make(&q, &m[i]); S.path[0] = p.key; sc[i] = -dive(&q, DEPTH[level] - 1, -INF, INF, 1, NULL); if (S.stop) { sc[i] = -INF; if (i) break; } if (sc[i] > top) top = sc[i]; }
        k = i < n ? i : n;
        for (i = 0; i < k; i++) if (sc[i] >= top - LOOSE[level] && RND() % (unsigned)++ok == 0) best = m[i];
        score = top; if (note) note->depth = DEPTH[level];
    } else for (d = 1; d <= DEPTH[level]; d++) {
        Mv b = best;
        int s = dive(&p, d, -INF, INF, 0, &b);
        if (!S.stop || s > -INF) { best = b; if (!S.stop) { score = s; if (note) note->depth = d; } }
        if (S.stop || abs(score) > BRAIN_WIN - 500) break;
    }
    if (note) { note->score = score; note->nodes = S.nodes; }
    for (n = ck_moves(g, c, CK_MAX_MOVES), i = 0; i < n; i++) if (same(&c[i], &best)) { *out = c[i]; break; }
    return 1;
}
#ifdef BRAIN_TEST
void brain_forget(void);                                    /* when two of them play each other: no peeking in the other one's table */
void brain_forget(void) { if (S.tt) memset(S.tt, 0, ((size_t)1 << TT_BITS) * sizeof *S.tt); }
long brain_count(const CkGame *g, int depth);
static long count(const Pos *p, int depth) { Mv m[MAX_MOVES]; int n = moves(p, m), i; long t = 0; if (!depth) return 1; for (i = 0; i < n; i++) { Pos q = *p; make(&q, &m[i]); t += count(&q, depth - 1); } return t; }
long brain_count(const CkGame *g, int depth) { Pos p; ready(); load(g, &p); return count(&p, depth); }
int brain_agrees(const CkGame *g);                          /* the same moves as the rules, and the same keys after them? */
int brain_agrees(const CkGame *g)
{
    CkMove c[CK_MAX_MOVES]; Mv m[MAX_MOVES]; Pos p; int n = ck_moves(g, c, CK_MAX_MOVES), k, i, j;
    ready(); load(g, &p); k = moves(&p, m);
    for (i = 0; i < n; i++) {
        CkGame h = *g; Pos q = p;
        for (j = 0; j < k && !same(&c[i], &m[j]); j++) ;
        if (j == k) return 0;
        ck_make(&h, &c[i]); make(&q, &m[j]);
        if (q.key != ck_key(&h) || q.quiet != h.quiet_plies) return 0;
    }
    for (j = 0; j < k; j++) { for (i = 0; i < n && !same(&c[i], &m[j]); i++) ; if (i == n) return 0; }
    return 1;
}
#endif
