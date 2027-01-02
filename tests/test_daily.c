/* The Daily Challenge: every puzzle is what it says it is, and a day is kept. */
#include "daily.h"
#include "game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static int worth(const CkGame *g, char side) { int m, k; ck_count(g, side, &m, &k); return m * 2 + k * 3; }
int main(void)
{
    static Game g;
    DailyRow r, w, x, b[8];
    int d, i, kinds[5] = { 0 };
    for (d = 0; d < PUZZLE_DAYS; d++) for (i = 0; i < PUZZLES; i++) {
        const char *p = g_puzzle[d][i], *q = strchr(p, '|');
        char pos[64], me; CkMove l[CK_MAX_MOVES]; int n, was, gave = 0;
        assert(q && q - p < CK_FEN_MAX); snprintf(pos, sizeof pos, "%.*s", (int)(q - p), p);
        assert(game_new(&g, pos)); me = g.b.turn; was = worth(&g.b, me) - worth(&g.b, me == CK_RED ? CK_BLACK : CK_RED);
        assert(ck_moves(&g.b, l, CK_MAX_MOVES) >= 4 && !l[0].n_caps);                      /* a choice, and no jump to take */
        for (q++; *q; ) {
            char t[40]; CkMove m; int len = (int)strcspn(q, " ");
            snprintf(t, sizeof t, "%.*s", len, q); q += len; while (*q == ' ') q++;
            n = ck_moves(&g.b, l, CK_MAX_MOVES); assert(ck_parse(&g.b, t, &m) == 1);
            if (g.b.turn != me) { assert(n == 1 && m.n_caps); gave += m.n_caps; }            /* they have no choice */
            assert(game_play(&g, &m));
        }
        assert(g.b.turn != me && gave);
        if (ck_moves(&g.b, l, CK_MAX_MOVES)) assert(!l[0].n_caps && worth(&g.b, me) - worth(&g.b, g.b.turn) >= was + 4);      /* two men up and nothing to take back, or it's won */
        n = (g.n + 1) / 2; assert(i < 2 ? n == 2 : n >= 3 && n <= 4); kinds[n]++;
    }
    daily_get("Ann", 20261231, &r); w = x = r; assert(!r.step && !r.streak && !r.score);
    r.step = PUZZLES; r.score = 210; r.streak = 1; assert(daily_put(&w, &r) == 1);
    { DailyRow y = x; y.step = PUZZLES; y.score = 450; assert(daily_put(&x, &y) == -1); daily_get("Ann", 20261231, &y); assert(y.score == 210); }      /* another node, still at the start of the day */
    daily_get("Ann", 20270101, &r); assert(!r.step && r.streak == 1);      /* over New Year */
    daily_get("Ann", 20270102, &r); assert(!r.streak);
    daily_get("Bob", 20261231, &r); w = r; r.step = PUZZLES; r.score = 300; daily_put(&w, &r); assert(daily_board(20261231, b, 8) == 2 && !strcmp(b[0].name, "Bob"));
    assert(daily_index(20270101) == (daily_index(20261231) + 1) % PUZZLE_DAYS);
    /* a file that is there but can't be read is left alone */
    if (geteuid()) {
        char was[4096] = "", now[4096] = ""; FILE *f = fopen("data/daily.dat", "r"); size_t n = fread(was, 1, sizeof was - 1, f); fclose(f); assert(n > 10);
        chmod("data/daily.dat", 0); daily_get("Cy", 20261231, &r); w = r; r.step = 1; assert(!daily_put(&w, &r)); daily_rename("Ann", "Zed");
        chmod("data/daily.dat", 0644); f = fopen("data/daily.dat", "r"); n = fread(now, 1, sizeof now - 1, f); fclose(f); assert(!strcmp(was, now));
    }
    printf("daily: all good (%d of two moves, %d of three, %d of four)\n", kinds[2], kinds[3], kinds[4]);
    return 0;
}
