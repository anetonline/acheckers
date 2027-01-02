/* ANetCHECKERS -- matches between two callers.  See match.h. */
#include "match.h"
#include "files.h"
#include "net.h"
#include "points.h"
#include "scorehub.h"
#include "term.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#define PATH "data/games.dat"
#define LOCK "data/games.lock"
#define HERE "data/online.dat"
#define HERE_LOCK "data/online.lock"
#define OLD "data/matches.dat"
#define DAY 86400LL

/* ---- the file: a line each, tabs between ---- */
static void put(FILE *f, const Match *m)
{
    fprintf(f, "%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%lld\t%s\t%s\t%s\t%s\n", m->id, m->name[0], m->name[1], m->state, m->asker, m->winner, m->why, m->points, m->draw,
            m->seen[0], m->seen[1], m->since, m->start, m->say[0], m->say[1], m->moves);
}
static int take(char *line, Match *m)
{
    char *f[16], *p = line;
    int n = 0;
    line[strcspn(line, "\r\n")] = 0;
    for (;;) { f[n++] = p; if (n == 16 || !(p = strchr(p, '\t'))) break; *p++ = 0; }
    if (n < 16 || !f[0][0] || !f[1][0] || !f[2][0]) return 0;
    memset(m, 0, sizeof *m - sizeof m->moves);      /* what net.c fills in stays 0 */
    snprintf(m->id, sizeof m->id, "%.31s", f[0]); snprintf(m->name[0], sizeof m->name[0], "%.63s", f[1]); snprintf(m->name[1], sizeof m->name[1], "%.63s", f[2]);
    m->state = atoi(f[3]); m->asker = atoi(f[4]) == 1; m->winner = atoi(f[5]); m->why = atoi(f[6]); m->points = atoi(f[7]); m->draw = atoi(f[8]); m->seen[0] = atoi(f[9]); m->seen[1] = atoi(f[10]); m->since = atoll(f[11]);
    snprintf(m->start, sizeof m->start, "%.47s", f[12]); snprintf(m->say[0], MATCH_SAY, "%.63s", f[13]); snprintf(m->say[1], MATCH_SAY, "%.63s", f[14]);
    snprintf(m->moves, sizeof m->moves, "%.11199s", f[15]);
    return m->state >= MATCH_OFFERED && m->state <= MATCH_DONE && m->winner >= 0 && m->winner <= 2;
}
static Match *load(int *n)
{
    static char line[MATCH_MOVES + 700];
    int cap = 16;
    Match *a = malloc(sizeof *a * (size_t)cap);
    int bad = 0;
    FILE *f = a ? open_kept(PATH, &bad) : NULL;
    *n = 0;
    if (bad) { free(a); return NULL; }                       /* there but unreadable: nobody gets to store an empty list over it */
    while (f && *n < MATCH_MAX && fgets(line, sizeof line, f)) {
        if (*n == cap) { Match *b = realloc(a, sizeof *a * (size_t)(cap * 2)); if (!b) break; a = b; cap *= 2; }
        *n += take(line, &a[*n]);
    }
    if (f) fclose(f);
    return a;
}
static int store(const Match *a, int n)
{
    FILE *f = fopen(PATH ".tmp", "w");
    long long now = (long long)time(NULL);
    int i, ok;
    if (!f) return 0;
    for (i = 0; i < n; i++) {                               /* what's over and known goes after a day (they count until then), what was never answered after a month */
        if (a[i].state == MATCH_DONE && ((a[i].seen[0] && a[i].seen[1] && now - a[i].since > DAY) || now - a[i].since > 30 * DAY)) continue;
        if (a[i].state == MATCH_OFFERED && now - a[i].since > 30 * DAY) continue;
        put(f, &a[i]);
    }
    ok = !ferror(f);
    if (fclose(f) || !ok) { remove(PATH ".tmp"); return 0; }
    return replace_file(PATH ".tmp", PATH);
}
static Match *find(Match *a, int n, const char *id) { int i; for (i = 0; i < n; i++) if (!strcmp(a[i].id, id)) return &a[i]; return NULL; }

/* a change to one match, with nobody else in between */
typedef struct { void *lock; Match *all, *m; int n; } Edit;
static int edit(Edit *e, const char *id)
{
    memset(e, 0, sizeof *e);
    if (!(e->lock = lock_file(LOCK))) return 0;
    e->all = load(&e->n);
    if (e->all && (!id || (e->m = find(e->all, e->n, id)))) return 1;
    free(e->all); unlock_file(e->lock);
    return 0;
}
static int done(Edit *e, int save) { int ok = !save || store(e->all, e->n); free(e->all); unlock_file(e->lock); return save && ok; }

int match_changed(void)
{
    static long long size = -1, when = -1;
    static long serial;
    struct stat st;
    long long s = 0, w = 0;
    int now;
    if (!stat(PATH, &st)) { s = (long long)st.st_size; w = (long long)st.st_mtime; }
    now = s != size || w != when;
    /* two changes within the clock's second and of one length would look alike: look again for a moment after each */
    if (now) serial = 3; else if (serial > 0) { serial--; now = 1; }
    size = s; when = w;
    return net_changed() | now;
}
/* The points of a match between BBSes: every door gives its own player theirs, once, after
 * playing the whole match through -- another BBS's word alone isn't enough. */
static void settle(Match *m)
{
    static char paid[32][20];
    static int at;
    Game *g;
    int i, ok = 0;
    if (!m->net || m->state != MATCH_DONE) return;
    if ((g = malloc(sizeof *g)) && match_game(m, g)) {
        CkResult over = game_result(g);
        ok = m->why < WHY_RESIGNED ? over == (CkResult)m->why && over != CK_ONGOING && m->winner == (over == CK_RED_WINS ? 0 : over == CK_BLACK_WINS ? 1 : 2) : over == CK_ONGOING;
    }
    free(g);
    if (!ok) { m->points = 0; return; }
    for (i = 0; i < 32; i++) if (!strcmp(paid[i], m->id)) return;
    snprintf(paid[at++ % 32], sizeof paid[0], "%.19s", m->id);
    points_net(m->name[m->side], m->winner == 2 ? OUTCOME_DRAW : m->winner == m->side ? OUTCOME_WIN : OUTCOME_LOSS, m->points, m->id);
}
int match_get(const char *id, Match *m)
{
    if (net_is(id)) { if (!net_get(id, m)) return 0; settle(m); return 1; }
    {
    int n, ok = 0;
    Match *a = load(&n), *p = a ? find(a, n, id) : NULL;
    if (p) { *m = *p; ok = 1; }
    free(a);
    return ok;
    }
}
int match_mine(const Match *m, const char *player) { return m->net ? m->side : !strcmp(m->name[0], player) ? 0 : !strcmp(m->name[1], player) ? 1 : -1; }
static int plies(const Match *m) { int n = 0; const char *p; for (p = m->moves; *p; p++) n += *p == ' '; return n; }
int match_turn(const Match *m)
{
    const char *p = strchr(m->start, ' ');
    return (plies(m) + (p && p[1] == 'b')) & 1;
}
int match_game(const Match *m, Game *g) { return game_new(g, m->start) && game_read(g, m->moves); }
/* what they'd want to see first */
static int rank(const Match *m, const char *player)
{
    int me = match_mine(m, player);
    if (m->state == MATCH_DONE) return 0;
    if (m->state == MATCH_OFFERED) return m->asker == me ? 4 : 1;
    return match_turn(m) == me ? 2 : 3;
}
int match_list(const char *player, Match **all)
{
    int n, i, j, k = 0;
    Match *a = load(&n), t;
    *all = a;
    if (!a) return 0;
    for (i = 0; i < n; i++) { int me = match_mine(&a[i], player); if (me >= 0 && !(a[i].state == MATCH_DONE && a[i].seen[me])) { if (k != i) a[k] = a[i]; k++; } }
    {                                                       /* and those with other BBSes */
        Match *b, *c;
        int w = net_list(&b);
        if (w && (c = realloc(a, sizeof *a * (size_t)(k + w)))) { *all = a = c; memcpy(a + k, b, sizeof *b * (size_t)w); for (i = k; i < k + w; i++) settle(&a[i]); k += w; }
        free(b);
    }
    for (i = 1; i < k; i++) for (j = i; j > 0 && rank(&a[j], player) < rank(&a[j - 1], player); j--) { t = a[j]; a[j] = a[j - 1]; a[j - 1] = t; }
    return k;
}
int match_waiting(const char *player, int *offers)
{
    Match *a;
    int n = match_list(player, &a), i, w = 0;
    *offers = 0;
    for (i = 0; i < n; i++) { int r = rank(&a[i], player); if (r == 1) ++*offers; else if (r == 0 || r == 2) w++; }
    free(a);
    return w;
}
int match_offer(const char *from, const char *to, int red)
{
    Edit e;
    Match *b, *m;
    int i;
    static unsigned serial;
    if (!strcmp(from, to) || !edit(&e, NULL)) return 0;
    for (i = 0; i < e.n; i++) if (e.all[i].state != MATCH_DONE && match_mine(&e.all[i], from) >= 0 && match_mine(&e.all[i], to) >= 0) { done(&e, 0); return -1; }
    if (e.n >= MATCH_MAX || !(b = realloc(e.all, sizeof *b * (size_t)(e.n + 1)))) { done(&e, 0); return 0; }
    e.all = b; m = &b[e.n++];
    memset(m, 0, sizeof *m);
do snprintf(m->id, sizeof m->id, "m%08llx%04x", (unsigned long long)time(NULL) & 0xffffffffULL, ((unsigned)term_now() + ++serial) & 0xffff); while (find(e.all, e.n - 1, m->id));
    snprintf(m->name[!red], sizeof m->name[0], "%s", from); snprintf(m->name[red], sizeof m->name[0], "%s", to);
    m->asker = !red; m->draw = -1; m->since = (long long)time(NULL);
    return done(&e, 1);
}
int match_offer_net(const char *key, int red)
{
    char b[80];
    snprintf(b, sizeof b, ",\"with\":\"%.20s\",\"red\":%d", key, red != 0);
    return net_do("offer", "", b);
}
static int net_yes(const char *op, const char *id, int yes) { char b[20]; snprintf(b, sizeof b, ",\"yes\":%d", yes != 0); return net_do(op, id, b) > 0; }
int match_answer(const char *id, int yes)
{
    Edit e;
    if (net_is(id)) return net_yes("answer", id, yes);
    if (!edit(&e, id)) return 0;
    if (e.m->state != MATCH_OFFERED) { done(&e, 0); return 0; }
    if (yes) { e.m->state = MATCH_ON; e.m->since = (long long)time(NULL); }
    else { *e.m = e.all[e.n - 1]; e.n--; }
    return done(&e, 1);
}
/* matches between these two that scored since midnight UTC */
static int scored_today(const Edit *e, const Match *m)
{
    long long day = (long long)time(NULL) / DAY;
    int i, n = 0;
    for (i = 0; i < e->n; i++) {
        const Match *a = &e->all[i];
        if (a != m && a->state == MATCH_DONE && a->points && a->since / DAY == day && match_mine(a, m->name[0]) >= 0 && match_mine(a, m->name[1]) >= 0) n++;
    }
    return n;
}
/* how it ended goes in once, and so do its points */
static void finish(Edit *e, Match *m, int winner, int why)
{
    int real = why < WHY_RESIGNED;                          /* played out on the board */
    m->state = MATCH_DONE; m->winner = winner; m->why = why; m->draw = -1; m->since = (long long)time(NULL); m->seen[0] = m->seen[1] = 0;
    if (plies(m) < MATCH_POINTS_PLIES && !(real && m->start[0])) m->points = real && winner != 2 ? POINTS_MATCH_QUICK : 0;
    else m->points = winner == 2 ? POINTS_MATCH_DRAW : POINTS_MATCH_WIN;
    if (scored_today(e, m) >= MATCH_POINTS_DAY) m->points = 0;
    points_match(m->name[0], m->name[1], winner, m->points);
}
static int over_winner(CkResult r) { return r == CK_RED_WINS ? 0 : r == CK_BLACK_WINS ? 1 : 2; }
static int move_net(const char *id, int side, int ply, const char *text)
{
    Match *m = malloc(sizeof *m);
    Game *g = malloc(sizeof *g);
    CkMove mv;
    CkResult over;
    char t[64], b[160];
    int ok = 0;
    if (m && g && net_get(id, m) && m->state == MATCH_ON && plies(m) == ply && match_turn(m) == side && match_game(m, g) && ck_parse(&g->b, text, &mv) == 1) {
        ck_move_text(&mv, t, sizeof t);
        if (game_play(g, &mv)) {
            over = game_result(g);
            if (over == CK_ONGOING) snprintf(b, sizeof b, ",\"ply\":%d,\"text\":\"%s\"", ply, t);
            else snprintf(b, sizeof b, ",\"ply\":%d,\"text\":\"%s\",\"why\":%d,\"winner\":%d", ply, t, (int)over, over_winner(over));
            ok = net_do("move", id, b) > 0;
            if (!ok && net_get(id, m) && plies(m) > ply) { if (match_game(m, g) && g->n > ply) { ck_move_text(&g->m[ply], b, sizeof b); ok = !strcmp(b, t); } }      /* it arrived, only the answer didn't */
        }
    }
    free(m); free(g);
    return ok;
}
int match_move(const char *id, int side, int ply, const char *text)
{
    if (net_is(id)) return move_net(id, side, ply, text);
    {
    Edit e;
    Game *g;
    CkMove mv;
    CkResult over;
    char t[64];
    int ok = 0;
    if (!edit(&e, id)) return 0;
    g = malloc(sizeof *g);
    if (g && e.m->state == MATCH_ON && plies(e.m) == ply && match_turn(e.m) == side && match_game(e.m, g) && ck_parse(&g->b, text, &mv) == 1) {
        ck_move_text(&mv, t, sizeof t);
        if (strlen(e.m->moves) + strlen(t) + 2 < MATCH_MOVES && game_play(g, &mv)) {
            strcat(e.m->moves, t); strcat(e.m->moves, " ");
            e.m->since = (long long)time(NULL); if (e.m->draw != side) e.m->draw = -1;
            over = game_result(g);
            if (over != CK_ONGOING) finish(&e, e.m, over_winner(over), over);
            ok = 1;
        }
    }
    free(g);
    return done(&e, ok);
}
}
int match_end(const char *id, int winner, int why)
{
    Edit e;
    if (net_is(id)) return why == WHY_AGREED ? net_yes("draw", id, 1) : net_do(why == WHY_AWAY ? "claim" : "resign", id, "") > 0;
    if (!edit(&e, id)) return 0;
    if (e.m->state != MATCH_ON) { done(&e, 0); return 0; }
    finish(&e, e.m, winner, why);
    return done(&e, 1);
}
int match_draw(const char *id, int side)
{
    Edit e;
    if (net_is(id)) return net_yes("draw", id, side >= 0);
    if (!edit(&e, id)) return 0;
    if (e.m->state != MATCH_ON) { done(&e, 0); return 0; }
    e.m->draw = side;
    return done(&e, 1);
}
int match_say(const char *id, int side, const char *text)
{
    Edit e;
    char *p;
    if (net_is(id)) {
        char t[MATCH_SAY], q[2 * MATCH_SAY], b[2 * MATCH_SAY + 20];
        snprintf(t, sizeof t, "%.63s", text);
        for (p = t; *p; p++) if ((unsigned char)*p < 32 || (unsigned char)*p > 126) *p = '?'; else if (*p == '|') *p = '/'; else if (*p == '\\') *p = '/';
        if (!t[0] || !hub_json_escape(t, q, sizeof q)) return 0;
        snprintf(b, sizeof b, ",\"text\":\"%s\"", q);
        return net_do("say", id, b) > 0;
    }
    if (!edit(&e, id)) return 0;
    snprintf(e.m->say[side], MATCH_SAY, "%.63s", text);
    for (p = e.m->say[side]; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
    return done(&e, 1);
}
int match_seen(const char *id, int side)
{
    Edit e;
    if (net_is(id)) return net_do("seen", id, "") > 0;
    if (!edit(&e, id)) return 0;
    e.m->seen[side] = 1;
    return done(&e, 1);
}
int match_has(const char *player)
{
    int n, i, hit = 0;
    Match *a = load(&n);
    for (i = 0; a && i < n; i++) hit |= match_mine(&a[i], player) >= 0;
    free(a);
    return hit;
}
void match_rename(const char *from, const char *to)
{
    Edit e;
    int i, k;
    if (!edit(&e, NULL)) return;
    for (i = 0; i < e.n; i++) for (k = 0; k < 2; k++) if (!strcmp(e.all[i].name[k], from)) snprintf(e.all[i].name[k], sizeof e.all[i].name[k], "%s", to);
    done(&e, 1);
}

/* ---- 1.0.x: a line for each match, | between, the position without its moves; the finished ones that
 * have their points are in points-credited.dat ---- */
static int credited(const char *id)
{
    FILE *f = fopen(POINTS_CREDITED, "r");
    char line[96];
    int hit = 0;
    if (!f) return 0;
    while (!hit && fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; hit = !strncmp(line, "M:", 2) && !strcmp(line + 2, id); }
    fclose(f);
    return hit;
}
static void bring(Edit *e, char *line)
{
    char *f[11], *p = line;
    int n = 0, result;
    Match *b;
    Game *g;
    line[strcspn(line, "\r\n")] = 0;
    for (;;) { f[n++] = p; if (n == 11 || !(p = strchr(p, '|'))) break; *p++ = 0; }
    if (n < 10 || !f[0][0] || !f[3][0] || !f[4][0] || !strcmp(f[3], f[4])) return;
    result = atoi(f[2]);                                    /* 1 red, 2 black, 3 a draw */
    if (atoi(f[1])) { if (result >= 1 && result <= 3 && !credited(f[0])) points_match(f[3], f[4], result - 1, result == 3 ? POINTS_MATCH_DRAW : POINTS_MATCH_WIN); return; }
    if (find(e->all, e->n, f[0]) || e->n >= MATCH_MAX || !(b = realloc(e->all, sizeof *b * (size_t)(e->n + 1)))) return;
    e->all = b; b += e->n;
    memset(b, 0, sizeof *b);
    snprintf(b->id, sizeof b->id, "%.23s", f[0]); snprintf(b->name[0], sizeof b->name[0], "%.63s", f[3]); snprintf(b->name[1], sizeof b->name[1], "%.63s", f[4]);
    snprintf(b->start, sizeof b->start, "%.47s", f[5]);
    b->state = MATCH_ON; b->draw = f[8][0] == 'r' ? 0 : f[8][0] == 'b' ? 1 : -1; b->since = (long long)time(NULL);      /* the two weeks start again */
    if ((g = malloc(sizeof *g)) && game_new(g, b->start)) {
        CkResult over = game_result(g);
        e->n++;
        if (over != CK_ONGOING) finish(e, b, over_winner(over), over);
    }
    free(g);
}
void match_import(void)
{
    FILE *f = fopen(OLD, "r");
    char line[512];
    Edit e;
    if (!f) return;
    fclose(f);
    if (!edit(&e, NULL)) return;
    if (!(f = fopen(OLD, "r"))) { done(&e, 0); return; }    /* another node did it while we waited */
    while (fgets(line, sizeof line, f)) bring(&e, line);
    fclose(f);
    if (store(e.all, e.n)) { remove(OLD ".done"); rename(OLD, OLD ".done"); }
    free(e.all); unlock_file(e.lock);
}

/* ---- who is here ---- */
typedef struct { char name[64], where[32]; long long at; } Here;
static int here_load(Here *h, int max)
{
    FILE *f = fopen(HERE, "r");
    char line[200];
    long long now = (long long)time(NULL);
    int n = 0;
    if (!f) return 0;
    while (n < max && fgets(line, sizeof line, f)) {
        char *a = strchr(line, '\t'), *b = a ? strchr(a + 1, '\t') : NULL;
        line[strcspn(line, "\r\n")] = 0;
        if (!b) continue;
        *a++ = 0; *b++ = 0;
        h[n].at = atoll(line); snprintf(h[n].where, sizeof h[n].where, "%.31s", a); snprintf(h[n].name, sizeof h[n].name, "%.63s", b);
        if (now - h[n].at < 60 && now >= h[n].at - 5) n++;
    }
    fclose(f);
    return n;
}
static void here_put(const char *player, const char *where)      /* where NULL: gone */
{
    Here h[128];
    void *l = lock_file(HERE_LOCK);
    FILE *f;
    int n, i;
    if (!l) return;
    n = here_load(h, 127);
    for (i = 0; i < n; i++) if (!strcmp(h[i].name, player)) { h[i--] = h[n - 1]; n--; }
    if (where) { snprintf(h[n].name, sizeof h[n].name, "%.63s", player); snprintf(h[n].where, sizeof h[n].where, "%.31s", where); h[n++].at = (long long)time(NULL); }
    if ((f = fopen(HERE ".tmp", "w"))) {
        for (i = 0; i < n; i++) fprintf(f, "%lld\t%s\t%s\n", h[i].at, h[i].where, h[i].name);
        if (fclose(f)) remove(HERE ".tmp"); else replace_file(HERE ".tmp", HERE);
    }
    unlock_file(l);
}
void here_beat(const char *player, const char *where)
{
    static uint64_t next;
    static char was[32] = "?";
    if (term_now() < next && !strcmp(was, where)) return;
    next = term_now() + 20000; snprintf(was, sizeof was, "%.31s", where);
    here_put(player, where);
}
void here_gone(const char *player) { here_put(player, NULL); }
int here_is(const char *player, char *where, int n)
{
    Here h[128];
    int i, k = here_load(h, 128);
    for (i = 0; i < k; i++) if (!strcmp(h[i].name, player)) { if (where) snprintf(where, (size_t)n, "%s", h[i].where); return 1; }
    return 0;
}
