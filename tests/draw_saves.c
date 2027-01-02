/* Two saved games of forty half moves for tests/play.py: "Ahead" has three kings against one, "Behind" one against three.
 * Run in an empty folder with a data folder in it. */
#include "saves.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void make(const char *who, const char *start)
{
    static Game g;
    GameInfo info = { MODE_COMPUTER, 3, 0, 'r' };
    unsigned seed = 1;
    for (;; seed++) {
        int i;
        srand(seed); assert(game_new(&g, start));
        for (i = 0; i < 40; i++) {                           /* wander about, never a capture on offer */
            CkMove l[CK_MAX_MOVES]; int n = ck_moves(&g.b, l, CK_MAX_MOVES);
            if (!n || l[0].n_caps || !game_play(&g, &l[rand() % n]) || game_result(&g) != CK_ONGOING) break;
        }
        if (i == 40) { CkMove l[CK_MAX_MOVES]; int n = ck_moves(&g.b, l, CK_MAX_MOVES); if (n && !l[0].n_caps) break; }
        assert(seed < 2000000);
    }
    info.me = g.b.turn; save_fresh(); assert(save_put(who, &g, &info) == 1);
}
int main(void)
{
    /* squares 1-4 are a1 c1 e1 g1; the side to move is red */
    make("Ahead",  "RR.R.....................B...... r 0");
    make("Behind", "R........................B..BB.. r 0");
    return 0;
}
