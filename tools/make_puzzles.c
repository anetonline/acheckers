/* ANetCHECKERS -- finds shots for the Daily Challenge in games the computer plays against itself.
 *   gcc -O2 -Isrc -o make_puzzles tools/make_puzzles.c src/checkers.c -lm && ./make_puzzles SEED HOW_MANY [LEAST_MOVES] >> found.txt
 * A shot: give something away, and jump back for more.  Every reply is the only move there is, and at
 * every step the shot's move is better than any other by more than a man, looking well ahead.
 * A line: moves, given away, pieces on the board, gain, position | the moves. */
#include "../src/brain.c"
#include <stdio.h>
#define LONGEST 4
static uint32_t R;
static unsigned rnd(unsigned n) { R ^= R << 13; R ^= R >> 17; R ^= R << 5; return (R >> 3) % n; }
static int worth(const Pos *p, int s) { return bits(p->p[s]) * 2 + bits(p->p[s] & p->k); }      /* in half men */
static int lead(const Pos *p, int s) { return worth(p, s) - worth(p, !s); }
static int look(const Pos *p, const Mv *m, int depth) { Pos q = *p; make(&q, m); S.path[0] = p->key; return -dive(&q, depth, -INF, INF, 1, NULL); }
/* lines of n of our moves, all of their replies forced, that end with us at least two men better off */
typedef struct { Mv m[LONGEST * 2]; int n, gave; } Line;
static Line L[64];
static int NL;
static void seek(const Pos *p, int us, int was, int left, Line *l)
{
    Mv m[MAX_MOVES], r[MAX_MOVES];
    int n = moves(p, m), i, k;
    for (i = 0; i < n; i++) {
        Pos q = *p, t;
        if (!l->n && m[i].caps) return;                     /* it starts with a quiet move */
        make(&q, &m[i]); l->m[l->n++] = m[i];
        k = moves(&q, r);
        if (left == 1) { if (m[i].caps && (!k || !r[0].caps) && (!k || lead(&q, us) - was >= 4) && NL < 64) L[NL++] = *l; }
        else if (k == 1 && r[0].caps) { int g = l->gave; t = q; make(&t, &r[0]); l->gave += bits(r[0].caps); l->m[l->n++] = r[0]; seek(&t, us, was, left - 1, l); l->n--; l->gave = g; }
        l->n--;
    }
}
static int sound(const Pos *p0, const Line *l)              /* at every step the only good move? */
{
    Pos p = *p0;
    Mv m[MAX_MOVES];
    int i, j, n, choices = 0;
    for (i = 0; i < l->n; i++) {
        if (!(i & 1)) {
            int s, ok = 0;
            n = moves(&p, m); choices += n - 1;
            s = look(&p, &l->m[i], 8);
            if (s < 150) return 0;
            for (j = 0; j < n; j++) { if (m[j].from == l->m[i].from && m[j].to == l->m[i].to && m[j].caps == l->m[i].caps) { ok++; continue; } if (look(&p, &m[j], 9) > s - 130) return 0; }
            if (ok != 1) return 0;
        }
        make(&p, &l->m[i]);
    }
    return choices >= 5;
}
static void show(const Pos *p, const CkGame *g, const Line *l)
{
    CkGame h = *g;
    char t[64], pos[CK_FEN_MAX];
    int i, k, n;
    Pos e = *p;
    for (i = 0; i < l->n; i++) make(&e, &l->m[i]);
    h.quiet_plies = 0; ck_save(&h, pos, sizeof pos);
    printf("%d %d %d %d %s|", (l->n + 1) / 2, l->gave, bits(p->p[0] | p->p[1]), lead(&e, p->side) - lead(p, p->side), pos);
    for (i = 0; i < l->n; i++) {
        CkMove c[CK_MAX_MOVES];
        n = ck_moves(&h, c, CK_MAX_MOVES);
        for (k = 0; k < n && !same(&c[k], &l->m[i]); k++) ;
        if (k == n) { fprintf(stderr, "the rules don't know that move\n"); exit(1); }
        ck_move_text(&c[k], t, sizeof t); printf("%s%s", i ? " " : "", t); ck_make(&h, &c[k]);
    }
    printf("\n"); fflush(stdout);
}
int main(int argc, char **argv)
{
    int want = argc > 2 ? atoi(argv[2]) : 10, least = argc > 3 ? atoi(argv[3]) : 2, got = 0;
    long games = 0;
    R = (uint32_t)(argc > 1 ? atoi(argv[1]) : 1) * 2654435761u | 1;
    ready(); S.tt = calloc((size_t)1 << TT_BITS, sizeof *S.tt); S.end = ~0ull;
    while (got < want) {
        CkGame g;
        int ply, had = 0;
        ck_init(&g); games++;
        for (ply = 0; ply < 90; ply++) {
            CkMove c[CK_MAX_MOVES];
            Mv m[MAX_MOVES], b;
            Pos p;
            int n = ck_moves(&g, c, CK_MAX_MOVES), i, d, all;
            if (!n || ck_result(&g) != CK_ONGOING) break;
            load(&g, &p); p.quiet = 0; n = moves(&p, m); all = bits(p.p[0] | p.p[1]);
            if (n >= 4 && !m[0].caps && all <= 20 && all >= 5 && abs(lead(&p, 0)) <= 3) for (d = LONGEST; d >= least; d--) if (!(had >> d & 1)) {
                Line l;
                memset(&l, 0, sizeof l); NL = 0; seek(&p, p.side, lead(&p, p.side), d, &l);
                for (i = 0; i < NL; i++) if (sound(&p, &L[i])) { show(&p, &g, &L[i]); had |= 1 << d; got++; break; }
            }
            if (ply < 5 || rnd(6) == 0) b = m[rnd((unsigned)n)];
            else { memset(S.killer, -1, sizeof S.killer); S.path[0] = p.key; dive(&p, 2 + (int)rnd(3), -INF, INF, 0, &b); }
            for (n = ck_moves(&g, c, CK_MAX_MOVES), i = 0; i < n && !same(&c[i], &b); i++) ;
            if (i == n) break;
            ck_make(&g, &c[i]);
        }
    }
    fprintf(stderr, "%ld games\n", games);
    return 0;
}
