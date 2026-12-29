/* ANetCHECKERS -- a game with all its moves.  See game.h. */
#include "game.h"
#include <stdio.h>
#include <string.h>
int game_new(Game *g, const char *start)
{
    g->n = 0; snprintf(g->start, sizeof g->start, "%s", start ? start : "");
    ck_init(&g->b);
    return !g->start[0] || ck_load(&g->b, g->start);
}
int game_play(Game *g, const CkMove *m)
{
    if (g->n >= GAME_MOVES) return 0;
    g->m[g->n++] = *m; ck_make(&g->b, m);
    return 1;
}
void game_back(Game *g, int plies)
{
    char start[CK_FEN_MAX];
    int i, n = g->n - plies;
    if (n < 0) n = 0;
    snprintf(start, sizeof start, "%s", g->start); game_new(g, start);
    for (i = 0; i < n; i++) ck_make(&g->b, &g->m[i]);       /* game_new() leaves the moves where they are */
    g->n = n;
}
int game_read(Game *g, const char *p)
{
    while (*p) {
        char t[64];
        CkMove m;
        size_t len = strcspn(p, " ");
        if (len >= sizeof t) return 0;
        memcpy(t, p, len); t[len] = 0;
        if (len && (ck_parse(&g->b, t, &m) != 1 || !game_play(g, &m))) return 0;
        p += len; while (*p == ' ') p++;
    }
    return 1;
}
CkResult game_result(const Game *g)
{
    CkResult r = ck_result(&g->b);
    return r == CK_ONGOING && g->n >= GAME_MOVES ? CK_DRAW_40 : r;
}
const char *game_words(CkResult r) { return r == CK_DRAW_40 ? "40 moves each without a jump or a man moved" : r == CK_DRAW_REPEAT ? "the same position three times" : ""; }
void game_short(const CkMove *m, char out[8])
{
    char a[3], b[3];
    ck_square_name(m->from, a); ck_square_name(m->path[m->n_path - 1], b);
    snprintf(out, 8, "%s%c%s", a, m->n_caps ? 'x' : '-', b);
}
