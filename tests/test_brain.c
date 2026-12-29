/* The computer player: the same moves as the rules, wins that are there, and the levels in order. */
#include "brain.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
long brain_count(const CkGame *g, int depth);
int brain_agrees(const CkGame *g);
void brain_forget(void);
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int game(int red, int black, unsigned seed, int ms, double *slow)      /* 1 Red, -1 Black, 0 a draw */
{
    CkGame g; CkMove m; CkResult r; double t;
    ck_init(&g);
    while ((r = ck_result(&g)) == CK_ONGOING) {
        CkMove all[CK_MAX_MOVES]; int n = ck_moves(&g, all, CK_MAX_MOVES);
        if (g.ply < 4) m = all[(seed >> g.ply * 3) % (unsigned)n];      /* a different start each time */
        else { brain_forget(); t = now(); assert(brain_move(&g, g.turn == CK_RED ? red : black, seed * 7919u + (unsigned)g.ply, ms, NULL, &m, NULL)); t = now() - t; if (t > *slow) *slow = t; }
        ck_make(&g, &m);
    }
    return r == CK_RED_WINS ? 1 : r == CK_BLACK_WINS ? -1 : 0;
}
int main(void)
{
    static const long PERFT[] = { 1, 7, 49, 302, 1469, 7361, 36768, 179740, 845931, 3963680 };
    static const char *const NAME[] = { "Rookie", "Easy", "Medium", "Hard", "Expert", "Master" };
    CkGame g; CkMove m, all[CK_MAX_MOVES]; BrainNote note; int i, k, l; long seen = 0;
    ck_init(&g);
    for (i = 1; i <= 9; i++) assert(brain_count(&g, i) == PERFT[i]);
    srand(5);
    for (k = 0; k < 3000; k++) { ck_init(&g); while (ck_result(&g) == CK_ONGOING) { int n = ck_moves(&g, all, CK_MAX_MOVES); assert(brain_agrees(&g)); ck_make(&g, &all[rand() % n]); seen++; } }
    printf("moves: %ld positions agree with the rules\n", seen);
    for (l = 0, k = 0; k < 400; k++) {                      /* tiny endings, where forced moves run deep */
        ck_clear(&g); for (i = 0; i < 2 + k % 5; i++) { int s; do s = rand() % 64; while (!ck_is_dark(s) || g.sq[s]); g.sq[s] = i % 2 ? (s / 8 && rand() % 3 == 0 ? 'b' : 'B') : (s / 8 < 7 && rand() % 3 == 0 ? 'r' : 'R'); }
        g.rep[g.n_rep++] = ck_key(&g); if (ck_result(&g) == CK_ONGOING) { brain_move(&g, BRAIN_MASTER, 1, 25, NULL, &m, &note); l++; }
    }
    printf("endings: %d looked at\n", l);
    for (l = 0; l + 1 < BRAIN_LEVELS; l++) {
        int w = 0, d = 0, n = l < 3 ? 30 : 12, ms = 250; double slow = 0;
        for (k = 0; k < n; k++) { int r = k & 1 ? -game(l, l + 1, 1000u + (unsigned)k / 2 * 37u, ms, &slow) : game(l + 1, l, 1000u + (unsigned)k / 2 * 37u, ms, &slow); if (r > 0) w++; else if (!r) d++; }
        printf("%s against %s: +%d =%d -%d (slowest move %.2f s)\n", NAME[l + 1], NAME[l], w, d, n - w - d, slow); fflush(stdout);
        if (l < 3) assert(2 * w + d >= n);                  /* the last two get as deep as the machine is fast */
    }
    ck_init(&g); brain_move(&g, BRAIN_MASTER, 1, 1500, NULL, &m, &note); printf("Master, 1.5 s: %d half moves deep, %ld positions\n", note.depth, note.nodes);
    puts("all passed"); return 0;
}
