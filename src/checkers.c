/* ANetCHECKERS -- checkers rules engine.  See checkers.h. */
#include "checkers.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_red(char p)  { return p == CK_RED_MAN || p == CK_RED_KING; }
static int is_black(char p){ return p == CK_BLACK_MAN || p == CK_BLACK_KING; }
static int is_king(char p) { return p == CK_RED_KING || p == CK_BLACK_KING; }
static int owned_by(char p, char side) { return side == CK_RED ? is_red(p) : is_black(p); }

/* the dark squares in position-string order: a1 c1 e1 g1 b2 d2 ... h8 */
static int dark_index(int k) { int r = k / 4; return r * 8 + (k % 4) * 2 + (r & 1); }

/* Zobrist-style keys from a fixed generator so keys match across runs */
static uint64_t Z[64][4], ZTURN;
static int z_ready;
static uint64_t splitmix(uint64_t *s)
{
    uint64_t z = (*s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
static void z_init(void)
{
    uint64_t s = 0x5eedc0ffee123ULL;
    int i, j;
    if (z_ready) return;
    for (i = 0; i < 64; i++) for (j = 0; j < 4; j++) Z[i][j] = splitmix(&s);
    ZTURN = splitmix(&s);
    z_ready = 1;
}
static int zp(char p) { return p == CK_RED_MAN ? 0 : p == CK_RED_KING ? 1 : p == CK_BLACK_MAN ? 2 : 3; }

uint64_t ck_key(const CkGame *g)
{
    uint64_t k = 0;
    int i;
    z_init();
    for (i = 0; i < 64; i++) if (g->sq[i]) k ^= Z[i][zp(g->sq[i])];
    if (g->turn == CK_BLACK) k ^= ZTURN;
    return k;
}

uint64_t ck_z(int sq, char piece) { z_init(); return piece ? Z[sq][zp(piece)] : ZTURN; }

void ck_clear(CkGame *g)
{
    memset(g, 0, sizeof *g);
    g->turn = CK_RED;
}

void ck_init(CkGame *g)
{
    int k;
    ck_clear(g);
    for (k = 0; k < 12; k++) g->sq[dark_index(k)] = CK_RED_MAN;
    for (k = 20; k < 32; k++) g->sq[dark_index(k)] = CK_BLACK_MAN;
    g->rep[g->n_rep++] = ck_key(g);
}

int ck_load(CkGame *g, const char *s)
{
    CkGame t;
    int k, q = 0;
    ck_clear(&t);
    if (!s || strlen(s) < 34) return 0;
    for (k = 0; k < 32; k++) {
        char c = s[k];
        if (c == '.') continue;
        if (c != 'r' && c != 'R' && c != 'b' && c != 'B') return 0;
        t.sq[dark_index(k)] = c;
    }
    if (s[32] != ' ' || (s[33] != 'r' && s[33] != 'b')) return 0;
    t.turn = s[33];
    if (s[34] == ' ') q = (int)strtol(s + 35, NULL, 10);
    if (q < 0 || q > CK_DRAW_PLIES) q = 0;
    t.quiet_plies = q;
    t.rep[t.n_rep++] = ck_key(&t);
    *g = t;
    return 1;
}

void ck_save(const CkGame *g, char *out, size_t outsize)
{
    char b[CK_FEN_MAX];
    int k;
    for (k = 0; k < 32; k++) b[k] = g->sq[dark_index(k)] ? g->sq[dark_index(k)] : '.';
    snprintf(b + 32, sizeof b - 32, " %c %d", g->turn, g->quiet_plies);
    snprintf(out, outsize, "%s", b);
}

int ck_square(const char *n)
{
    int f, r, sq;
    if (!n || !n[0] || !n[1]) return -1;
    f = tolower((unsigned char)n[0]) - 'a';
    r = n[1] - '1';
    if (f < 0 || f > 7 || r < 0 || r > 7) return -1;
    sq = r * 8 + f;
    return ck_is_dark(sq) ? sq : -1;
}

void ck_square_name(int sq, char out[3])
{
    out[0] = (char)('a' + (sq & 7));
    out[1] = (char)('1' + (sq >> 3));
    out[2] = 0;
}

static const int DR[4] = { 1, 1, -1, -1 }, DF[4] = { -1, 1, -1, 1 };

/* directions a piece may move: men only forward (Red up, Black down) */
static int dir_ok(char p, int d)
{
    if (is_king(p)) return 1;
    return is_red(p) ? DR[d] > 0 : DR[d] < 0;
}

static int step(int sq, int d, int n)
{
    int r = (sq >> 3) + DR[d] * n, f = (sq & 7) + DF[d] * n;
    return (r < 0 || r > 7 || f < 0 || f > 7) ? -1 : r * 8 + f;
}

static int last_row(char p, int sq)
{
    return (is_red(p) && (sq >> 3) == 7) || (is_black(p) && (sq >> 3) == 0);
}

typedef struct { CkMove *out; int n, max; } MoveSink;

static void push(MoveSink *s, const CkMove *m)
{
    if (s->n < s->max) s->out[s->n] = *m;
    s->n++;
}

/* Depth-first search for jump sequences. Jumped pieces stay on the board
 * (as obstacles that can't be jumped again) until the move is complete,
 * as the rules require; the mover's start square counts as empty. */
static void jumps_from(const char *sq, char piece, int at, CkMove *m, char *taken, MoveSink *s)
{
    int d, any = 0;
    if (m->n_path >= CK_MAX_PATH) { push(s, m); return; }
    for (d = 0; d < 4; d++) {
        int over = step(at, d, 1), land = step(at, d, 2);
        if (!dir_ok(piece, d) || over < 0 || land < 0) continue;
        if (!sq[over] || owned_by(sq[over], is_red(piece) ? CK_RED : CK_BLACK) || taken[over]) continue;
        if (sq[land] && land != m->from) continue;
        any = 1;
        taken[over] = 1;
        m->path[m->n_path++] = (signed char)land;
        m->caps[m->n_caps++] = (signed char)over;
        if (!is_king(piece) && last_row(piece, land)) {   /* crowned: the move ends here */
            m->crowns = 1;
            push(s, m);
            m->crowns = 0;
        } else {
            jumps_from(sq, piece, land, m, taken, s);
        }
        m->n_path--;
        m->n_caps--;
        taken[over] = 0;
    }
    if (!any && m->n_caps) push(s, m);
}

static int gen(const CkGame *g, CkMove *out, int max_out, int captures_only)
{
    MoveSink s = { out, 0, max_out };
    char taken[64];
    int i, d;
    memset(taken, 0, sizeof taken);
    for (i = 0; i < 64; i++) {
        CkMove m;
        if (!owned_by(g->sq[i], g->turn)) continue;
        memset(&m, 0, sizeof m);
        m.from = (signed char)i;
        jumps_from(g->sq, g->sq[i], i, &m, taken, &s);
    }
    if (s.n || captures_only) return s.n < max_out ? s.n : max_out;
    for (i = 0; i < 64; i++) {
        char p = g->sq[i];
        if (!owned_by(p, g->turn)) continue;
        for (d = 0; d < 4; d++) {
            int to = step(i, d, 1);
            CkMove m;
            if (!dir_ok(p, d) || to < 0 || g->sq[to]) continue;
            memset(&m, 0, sizeof m);
            m.from = (signed char)i;
            m.path[0] = (signed char)to;
            m.n_path = 1;
            m.crowns = (unsigned char)(!is_king(p) && last_row(p, to));
            push(&s, &m);
        }
    }
    return s.n < max_out ? s.n : max_out;
}

int ck_moves(const CkGame *g, CkMove *out, int max_out) { return gen(g, out, max_out, 0); }

int ck_must_capture(const CkGame *g)
{
    CkMove tmp[CK_MAX_MOVES];
    return gen(g, tmp, CK_MAX_MOVES, 1) > 0;
}

void ck_make(CkGame *g, const CkMove *m)
{
    char p = g->sq[m->from];
    int end = m->path[m->n_path - 1], i;
    g->sq[m->from] = CK_EMPTY;
    for (i = 0; i < m->n_caps; i++) g->sq[m->caps[i]] = CK_EMPTY;
    if (m->crowns) p = is_red(p) ? CK_RED_KING : CK_BLACK_KING;
    g->sq[end] = p;
    if (m->n_caps || !is_king(p) || m->crowns) { g->quiet_plies = 0; g->n_rep = 0; }
    else g->quiet_plies++;
    g->turn = g->turn == CK_RED ? CK_BLACK : CK_RED;
    g->ply++;
    if (g->n_rep < CK_MAX_HISTORY) g->rep[g->n_rep++] = ck_key(g);
}

int ck_count(const CkGame *g, char side, int *men, int *kings)
{
    int i, m = 0, k = 0;
    for (i = 0; i < 64; i++) {
        if (!owned_by(g->sq[i], side)) continue;
        if (is_king(g->sq[i])) k++; else m++;
    }
    if (men) *men = m;
    if (kings) *kings = k;
    return m + k;
}

CkResult ck_result(const CkGame *g)
{
    CkMove tmp[CK_MAX_MOVES];
    int i, same = 0;
    if (ck_moves(g, tmp, CK_MAX_MOVES) == 0) return g->turn == CK_RED ? CK_BLACK_WINS : CK_RED_WINS;
    if (g->quiet_plies >= CK_DRAW_PLIES) return CK_DRAW_40;
    if (g->n_rep > 0) {
        uint64_t now = g->rep[g->n_rep - 1];
        for (i = 0; i < g->n_rep; i++) if (g->rep[i] == now) same++;
        if (same >= 3) return CK_DRAW_REPEAT;
    }
    return CK_ONGOING;
}

void ck_move_text(const CkMove *m, char *out, size_t outsize)
{
    char a[3], buf[64];
    size_t n;
    int i;
    ck_square_name(m->from, a);
    snprintf(buf, sizeof buf, "%s", a);
    for (i = 0; i < m->n_path; i++) {
        ck_square_name(m->path[i], a);
        n = strlen(buf);
        snprintf(buf + n, sizeof buf - n, "%c%s", m->n_caps ? 'x' : '-', a);
    }
    snprintf(out, outsize, "%s", buf);
}

int ck_parse(const CkGame *g, const char *text, CkMove *out)
{
    int sqs[CK_MAX_PATH + 1], n = 0, i, j, hits = 0;
    CkMove moves[CK_MAX_MOVES], *hit = NULL;
    int nm;
    const char *p = text;
    while (*p && n <= CK_MAX_PATH) {
        if (isalpha((unsigned char)*p) && p[1] >= '1' && p[1] <= '8') {
            int sq = ck_square(p);
            if (sq < 0) return 0;
            sqs[n++] = sq;
            p += 2;
        } else if (*p == '-' || *p == 'x' || *p == 'X' || *p == ' ' || *p == ':') {
            p++;
        } else {
            return 0;
        }
    }
    if (n < 2) return 0;
    nm = ck_moves(g, moves, CK_MAX_MOVES);
    for (i = 0; i < nm; i++) {
        CkMove *m = &moves[i];
        if (m->from != sqs[0] || m->path[m->n_path - 1] != sqs[n - 1]) continue;
        if (n > 2) {                           /* a full path: every square must match in order */
            if (m->n_path != n - 1) continue;
            for (j = 0; j < m->n_path; j++) if (m->path[j] != sqs[j + 1]) break;
            if (j < m->n_path) continue;
        }
        hits++;
        hit = m;
    }
    if (hits == 1) { *out = *hit; return 1; }
    return hits > 1 ? -1 : 0;
}

int ck_play(CkGame *g, const char *text) { CkMove m; if (ck_parse(g, text, &m) != 1) return 0; ck_make(g, &m); return 1; }

long ck_perft(CkGame *g, int depth)
{
    CkMove moves[CK_MAX_MOVES];
    long total = 0;
    int n, i;
    if (depth == 0) return 1;
    n = ck_moves(g, moves, CK_MAX_MOVES);
    if (depth == 1) return n;
    for (i = 0; i < n; i++) {
        CkGame c = *g;
        ck_make(&c, &moves[i]);
        total += ck_perft(&c, depth - 1);
    }
    return total;
}
