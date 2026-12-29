/* A caller without a screen, for tests/test_net.py: net_caller NAME COMMAND...  in a door's folder.
 * A file named gate: from move 6 on it becomes "at", and the caller holds that move until "at" is gone; a refused move leaves "refused".
 *   offer WHO COLOR(r/b) | accept | play (to the end, any moves) | points | list */
#include "brain.h"
#include "net.h"
#include "points.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
uint64_t term_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
void term_sleep(int ms) { usleep((unsigned)ms * 1000); }
int term_online(void) { return 1; }
static Game g;
int main(int argc, char **argv)
{
    const char *me = argv[1];
    Match *a, m;
    int i, k, n;
    srand((unsigned)getpid());
    (void)argc;
    if (!net_start(me)) { puts("no hub"); return 1; }
    net_live(1, "");
    for (i = 0; i < 100 && !net_changed(); i++) term_sleep(50);
    for (k = 2; k < argc; k++) {
        if (!strcmp(argv[k], "offer")) {
            static NetWho w[200];
            n = net_people(w, 200);
            for (i = 0; i < n && strcmp(w[i].name, argv[k + 1]); i++) ;
            printf("offer %d\n", i < n ? match_offer_net(w[i].key, argv[k + 2][0] == 'r') : -9); k += 2;
        } else if (!strcmp(argv[k], "accept")) {
            int ok = 0, t;
            for (t = 0; t < 200 && !ok; t++, term_sleep(50)) { n = net_list(&a); for (i = 0; i < n; i++) if (a[i].state == MATCH_OFFERED && a[i].asker != a[i].side) ok = match_answer(a[i].id, 1); free(a); }
            printf("accept %d\n", ok);
        } else if (!strcmp(argv[k], "play")) {
            char id[40] = "";
            uint64_t end = term_now() + 400000;
            int refused = 0;
            while (term_now() < end) {
                if (!id[0]) { n = net_list(&a); for (i = 0; i < n; i++) if (a[i].state == MATCH_ON) strcpy(id, a[i].id); free(a); if (!id[0]) { term_sleep(50); continue; } net_live(1, id); }
                if (!match_get(id, &m)) { term_sleep(50); continue; }
                if (m.state == MATCH_DONE) break;
                if (match_turn(&m) == m.side && match_game(&m, &g)) {
                    CkMove l[CK_MAX_MOVES]; char t[64];
                    term_sleep(80);
                    n = ck_moves(&g.b, l, CK_MAX_MOVES); ck_move_text(&l[rand() % n], t, sizeof t);
                    if (g.n >= 10 && !rename("gate", "at")) while (!access("at", F_OK) && term_now() < end) term_sleep(20);
                    if (!match_move(id, m.side, g.n, t)) { FILE *f = fopen("refused", "w"); if (f) fclose(f); refused++; term_sleep(200); }
                } else term_sleep(20);
            }
            n = match_game(&m, &g); printf("over %d why %d winner %d side %d plies %d points %d refused %d\n", m.state == MATCH_DONE && n, m.why, m.winner, m.side, g.n, m.points, refused);
            match_seen(id, m.side);
        } else if (!strcmp(argv[k], "list")) { n = match_list(me, &a); for (i = 0; i < n; i++) printf("match %s state %d winner %d points %d\n", a[i].id, a[i].state, a[i].winner, a[i].points); free(a); }
        else if (!strcmp(argv[k], "points")) { static PointsRow r[1024]; n = points_load(r, 1024); for (i = 0; i < n; i++) printf("%s has %ld, %ld-%ld-%ld\n", r[i].name, r[i].total, r[i].wins, r[i].losses, r[i].draws); }
        fflush(stdout);
    }
    net_stop();
    return 0;
}
