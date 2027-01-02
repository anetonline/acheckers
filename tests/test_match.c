/* Matches, with several nodes at once: test_match, in an empty folder with a data/ in it. */
#include "brain.h"
#include "match.h"
#include "points.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
uint64_t term_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
void term_sleep(int ms) { usleep((unsigned)ms * 1000); }
int term_online(void) { return 1; }
static long total(const char *who) { static PointsRow r[1024]; int n = points_load(r, 1024), i; for (i = 0; i < n; i++) if (!strcmp(r[i].name, who)) return r[i].total; return -1; }
static Match M;
static Game G;
static void id_of(const char *who, char *id) { Match *a; int n = match_list(who, &a); int i, at = 0; assert(n > 0); for (i = 0; i < n; i++) if (a[i].state == MATCH_OFFERED) at = i; strcpy(id, a[at].id); free(a); }
static void play_on(const char *id, int plies)              /* any legal moves; plies 0: to the end */
{
    CkMove l[CK_MAX_MOVES], m;
    char t[64];
    int n = 0;
    while ((!plies || n < plies) && match_get(id, &M) && M.state == MATCH_ON) {
        assert(match_game(&M, &G)); assert(ck_moves(&G.b, l, CK_MAX_MOVES) > 0); m = l[rand() % ck_moves(&G.b, l, CK_MAX_MOVES)];
        ck_move_text(&m, t, sizeof t); assert(match_move(id, match_turn(&M), G.n, t)); n++;
    }
}
static void begin(const char *a, const char *b, char *id) { assert(match_offer(a, b, 1) == 1); id_of(b, id); assert(match_answer(id, 1)); }
int main(void)
{
    char id[32]; int i, k, off, real = 0;
    time_t now = time(NULL);
    if (now % 86400 > 86400 - 60) sleep(61);                /* not across midnight UTC */
    /* 1.0.2's matches: one going, one won before anybody was told, done with its points, done without, one damaged */
    { FILE *f = fopen("data/matches.dat", "w");
      fputs("m1|0|0|Ann|Ben|rrrrrrrrrr.r..r.....bbbbbbbbbbbb b 1|c3-d4||-|100|\nm2|0|0|Cy|Dan|r............................... b 0|||-|100|\nm3|1|1|Eve|Fay|r............................... b 0||x|-|100|\nm4|1|3|Gus|Hal|r............................... b 0||x|-|100|\nm5|0|0|Ann\n", f); fclose(f);
      f = fopen("data/points-credited.dat", "w"); fputs("M:m3\n", f); fclose(f); }
    match_import(); match_import();
    assert(match_get("m1", &M) && M.state == MATCH_ON && match_turn(&M) == 1 && match_game(&M, &G)); assert(match_get("m2", &M) && M.state == MATCH_DONE && M.winner == 0 && M.points == 40);
    assert(total("Cy") == 40 && total("Eve") == -1 && total("Gus") == 15 && total("Hal") == 15 && access("data/matches.dat", F_OK));
    assert(match_move("m1", 1, 0, "b6a5") && match_get("m1", &M) && match_turn(&M) == 0 && !strcmp(M.moves, "b6-a5 "));
    assert(match_end("m1", 0, WHY_RESIGNED) && match_get("m1", &M) && !M.points);
    /* offers, and moves that aren't */
    assert(match_offer("Bob", "Joe", 1) == 1 && match_offer("Joe", "Bob", 1) == -1 && match_offer("Bob", "Bob", 1) == 0);
    assert(match_waiting("Joe", &off) == 0 && off == 1 && match_waiting("Bob", &off) == 0 && off == 0);
    id_of("Joe", id); assert(!match_move(id, 0, 0, "c3d4")); assert(match_answer(id, 1) && !match_answer(id, 0));
    assert(!match_move(id, 1, 0, "b6a5") && !match_move(id, 0, 1, "c3d4") && !match_move(id, 0, 0, "c3e5") && match_move(id, 0, 0, "c3d4"));
    /* giving up early is worth nothing, again and again */
    match_end(id, 0, WHY_RESIGNED);
    for (i = 0; i < 25; i++) { begin("Bob", "Joe", id); play_on(id, 1 + i % 19); if (match_get(id, &M) && M.state == MATCH_ON) match_end(id, 0, WHY_RESIGNED); }
    assert(total("Bob") == 0);
    /* played on, the same two score three times a day and no more; somebody else still counts */
    for (i = 0; i < 6; i++) { begin("Bob", "Joe", id); play_on(id, 24); assert(match_get(id, &M) && M.state == MATCH_ON); assert(match_end(id, i & 1, WHY_RESIGNED)); match_seen(id, 0); match_seen(id, 1); }
    assert(total("Bob") == 80 && total("Joe") == 40); assert(match_waiting("Bob", &off) <= 27);
    begin("Bob", "Kim", id); play_on(id, 24); match_end(id, 0, WHY_AGREED); assert(total("Bob") == 120);
    /* whole games to the end of the board: the same rules at both ends */
    for (i = 0; i < 40; i++) { char a[16], b[16]; sprintf(a, "p%d", i); sprintf(b, "q%d", i); begin(a, b, id); play_on(id, 0); assert(match_get(id, &M) && M.state == MATCH_DONE && M.why < WHY_RESIGNED); real++;
        assert(M.points == 40 || M.points == 15 || M.points == 10); assert(total(M.winner == 1 ? b : a) == M.points); }
    match_rename("Kim", "Kimberly"); assert(match_has("Kimberly") && !match_has("Kim"));
    /* eight nodes, each in its own match, all at once: nothing lost */
    for (i = 0; i < 8; i++) if (!fork()) { char a[8], b[8]; srand((unsigned)i); sprintf(a, "a%d", i); sprintf(b, "b%d", i); begin(a, b, id); play_on(id, 12); here_beat(a, id); _exit(0); }
    for (i = 0; i < 8; i++) { int st; wait(&st); assert(WIFEXITED(st) && !WEXITSTATUS(st)); }
    for (i = 0; i < 8; i++) { char a[8]; const char *p; sprintf(a, "a%d", i); id_of(a, id); assert(match_get(id, &M)); for (k = 0, p = M.moves; *p; p++) k += *p == ' '; assert(k == 12); assert(here_is(a, NULL, 0)); here_gone(a); assert(!here_is(a, NULL, 0)); }
    /* a file that is there but can't be read is left alone */
    if (geteuid()) {
        char was[4096] = "", now[4096] = ""; FILE *f = fopen("data/points.dat", "r"); size_t n = fread(was, 1, sizeof was - 1, f); fclose(f); assert(n > 10);
        chmod("data/points.dat", 0); points_vs_computer("Nobody", 5, OUTCOME_WIN); points_match("Nobody", "Else", 0, 50); points_rename("Nobody", "New"); points_net("Nobody", OUTCOME_WIN, 50, "unread");
        chmod("data/points.dat", 0644); f = fopen("data/points.dat", "r"); n = fread(now, 1, sizeof now - 1, f); fclose(f); assert(!strcmp(was, now));
    }
    printf("matches: all good (%d games played out)\n", real);
    return 0;
}
