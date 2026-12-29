/* ANetCHECKERS -- matches with callers of other BBSes.  See net.h. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE) && !defined(__APPLE__) && !defined(__FreeBSD__)
#define _POSIX_C_SOURCE 200809L
#endif
#include "net.h"
#include "points.h"
#include "scorehub.h"
#include "sha256.h"
#include "term.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef CRITICAL_SECTION Mutex;
#define M_INIT(m) InitializeCriticalSection(&(m))
#define M_LOCK(m) EnterCriticalSection(&(m))
#define M_UNLOCK(m) LeaveCriticalSection(&(m))
#define NAP(ms) Sleep(ms)
#else
#include <pthread.h>
typedef pthread_mutex_t Mutex;
#define M_INIT(m) pthread_mutex_init(&(m), NULL)
#define M_LOCK(m) pthread_mutex_lock(&(m))
#define M_UNLOCK(m) pthread_mutex_unlock(&(m))
#define NAP(ms) nanosleep(&(struct timespec){ (ms) / 1000, (ms) % 1000 * 1000000L }, NULL)
#endif
#define VER 2                                               /* the rules and the moves' spelling: both sides must have the same */
#define EVERY 20                                            /* seconds between looks from the menu; the server forgets who's here after 45 */

static Mutex s_mu;
static struct { int up, on, quit, live, serial, n; long long stamp; Match *all; char where[32], hash[20]; } N;      /* under s_mu */
static HubCfg s_cfg;
static char s_url[300], s_head[420], s_was[65];

/* ---- the line ---- */
static char *post(const char *op, const char *more, long *status)
{
    char where[32], sig[65], *body, *r;
    size_t n = strlen(more) + 700;
    if (!(body = malloc(n))) return NULL;
    M_LOCK(s_mu); snprintf(where, sizeof where, "%s", N.where); M_UNLOCK(s_mu);
    snprintf(body, n, "{%s,\"op\":\"%s\",\"timestamp\":%lld,\"where\":\"%s\"%s}", s_head, op, (long long)time(NULL), where, more);
    hmac_hex(s_cfg.secret, body, strlen(body), sig);
    r = hub_http(s_url, body, sig, status);
    free(body);
    return r;
}
/* id|side|red|bbs|black|bbs|state|asker|winner|why|counted|draw|since|here|say0|say1|moves */
static int read_match(char *line, Match *m, long long ahead)
{
    char *f[17], *p = line;
    int n, plies = 0;
    for (n = 0; n < 17; n++) { f[n] = p; if (n < 16) { if (!(p = strchr(p, '|'))) return 0; *p++ = 0; } }
    if (strlen(f[0]) != 16 || strlen(f[16]) >= MATCH_MOVES) return 0;
    memset(m, 0, sizeof *m);
    snprintf(m->id, sizeof m->id, "%s", f[0]); m->net = 1; m->side = atoi(f[1]) == 1;
    snprintf(m->name[0], sizeof m->name[0], "%s", f[2]); snprintf(m->bbs[0], sizeof m->bbs[0], "%s", f[3]); snprintf(m->name[1], sizeof m->name[1], "%s", f[4]); snprintf(m->bbs[1], sizeof m->bbs[1], "%s", f[5]);
    m->state = atoi(f[6]); m->asker = atoi(f[7]); m->winner = atoi(f[8]); m->why = atoi(f[9]); m->draw = atoi(f[11]);
    m->since = atoll(f[12]) + ahead; m->here = atoi(f[13]);
    snprintf(m->say[0], sizeof m->say[0], "%s", f[14]); snprintf(m->say[1], sizeof m->say[1], "%s", f[15]); strcpy(m->moves, f[16]);
    for (p = m->moves; *p; p++) plies += *p == ' ';
    if (m->state < MATCH_OFFERED || m->state > MATCH_DONE || m->asker < 0 || m->asker > 1 || m->winner < 0 || m->winner > 2) return 0;
    m->points = !atoi(f[10]) ? 0 : m->winner == 2 ? POINTS_MATCH_DRAW : plies < MATCH_POINTS_PLIES ? POINTS_MATCH_QUICK : POINTS_MATCH_WIN;
    return 1;
}
/* an answer with all the matches in it */
static void take(const char *r)
{
    long long n = 0, now = (long long)time(NULL), v, stamp = 0;
    char hash[20], key[16], *line;
    int i, k = 0;
    Match *a;
    if (!hub_json_str(r, "hash", hash, sizeof hash) || hub_json_num(r, "same", &v) || !hub_json_num(r, "n", &n) || n < 0 || n > 64) return;
    if (!hub_json_num(r, "now", &v)) v = now;
    hub_json_num(r, "stamp", &stamp);
    a = malloc(sizeof *a * (size_t)(n + 1)); line = malloc(MATCH_MOVES + 600);
    if (a && line) {
        for (i = 0; i < n; i++) { snprintf(key, sizeof key, "m%d", i); if (hub_json_str(r, key, line, MATCH_MOVES + 600) && read_match(line, &a[k], now - v)) k++; }
        M_LOCK(s_mu);
        if (stamp >= N.stamp) { Match *old = N.all; N.stamp = stamp; N.all = a; N.n = k; snprintf(N.hash, sizeof N.hash, "%s", hash); N.serial++; a = old; }      /* two answers can cross on the way */
        M_UNLOCK(s_mu);
    }
    free(a); free(line);
}
#ifdef _WIN32
static DWORD WINAPI look(LPVOID arg)
#else
static void *look(void *arg)
#endif
{
    char more[80];
    int bad = 0, i;
    (void)arg;
    if (s_was[0]) { long st = 0; char b[100]; snprintf(b, sizeof b, ",\"was\":\"%s\"", s_was); free(post("rename", b, &st)); }
    for (;;) {
        long st = 0;
        int live, quit;
        char *r;
        M_LOCK(s_mu); live = N.live; quit = N.quit; snprintf(more, sizeof more, ",\"have\":\"%s\",\"hold\":%d", N.hash, live ? 4 : 0); M_UNLOCK(s_mu);
        if (quit) break;
        r = post("matches", more, &st);
        if (r && st == 200) { take(r); bad = 0; } else bad++;
        free(r);
        M_LOCK(s_mu); if (N.on != (st == 200)) { N.on = st == 200; N.serial++; } M_UNLOCK(s_mu);
        /* a server that's down is asked less and less often */
        for (i = 0; i < (bad ? (bad > 6 ? 60 : bad * 5) * 10 : live ? 2 : EVERY * 10); i++) {
            M_LOCK(s_mu); quit = N.quit; live = N.live; M_UNLOCK(s_mu);
            if (quit || (live && !bad && i >= 2)) break;
            NAP(100);
        }
    }
    return 0;
}

/* ---- something the caller does: goes out from a thread too, so a slow line doesn't stop the screen ---- */
typedef struct { char op[12], more[400]; char *r; long st; int done, left; } Errand;
#ifdef _WIN32
static DWORD WINAPI errand(LPVOID arg)
#else
static void *errand(void *arg)
#endif
{
    Errand *e = arg;
    long st = 0;
    char *r = post(e->op, e->more, &st);
    int left;
    M_LOCK(s_mu); e->r = r; e->st = st; e->done = 1; left = e->left; M_UNLOCK(s_mu);
    if (left) { free(e->r); free(e); }                      /* nobody waits any more */
    return 0;
}
static char *ask(const char *op, const char *more, int ms, long *status)
{
    Errand *e = calloc(1, sizeof *e);
    uint64_t end = term_now() + (uint64_t)ms;
    char *r = NULL;
    int done = 0;
    *status = 0;
    if (!e) return NULL;
    snprintf(e->op, sizeof e->op, "%s", op); snprintf(e->more, sizeof e->more, "%s", more);
#ifdef _WIN32
    { HANDLE h = CreateThread(NULL, 0, errand, e, 0, NULL); if (!h) { free(e); return NULL; } CloseHandle(h); }
#else
    { pthread_t t; if (pthread_create(&t, NULL, errand, e)) { free(e); return NULL; } pthread_detach(t); }
#endif
    while (!done && term_now() < end) {
        M_LOCK(s_mu); done = e->done; M_UNLOCK(s_mu);
        if (!done) { if (term_online()) term_sleep(20); else NAP(20); }
    }
    M_LOCK(s_mu);
    if (e->done) { r = e->r; *status = e->st; done = 1; } else { e->left = 1; done = 0; }
    M_UNLOCK(s_mu);
    if (done) free(e);
    return r;
}
int net_do(const char *op, const char *id, const char *more)
{
    char b[380];
    long st;
    long long v = 0;
    char *r;
    if (!net_up()) return -1;
    if (id[0]) snprintf(b, sizeof b, ",\"match\":\"%s\"%s", id, more); else snprintf(b, sizeof b, "%s", more);
    r = ask(op, b, 12000, &st);
    if (r && st == 200) { take(r); hub_json_num(r, "done", &v); }
    free(r);
    return st == 200 ? v != 0 : -1;
}
int net_people(NetWho *w, int max)
{
    long st;
    long long n = 0;
    char *r, key[16], l[160];
    int i, k = 0;
    if (!net_up()) return -1;
    r = ask("people", "", 12000, &st);
    if (!r || st != 200 || !hub_json_num(r, "people", &n)) { free(r); return -1; }
    for (i = 0; i < n && k < max; i++) {
        char *a, *b, *c;
        snprintf(key, sizeof key, "p%d", i);
        if (!hub_json_str(r, key, l, sizeof l) || !(a = strchr(l, '|')) || !(b = strchr(a + 1, '|')) || !(c = strchr(b + 1, '|'))) continue;
        *a++ = *b++ = *c++ = 0;
        snprintf(w[k].key, sizeof w[k].key, "%.23s", l); w[k].here = atoi(a); snprintf(w[k].name, sizeof w[k].name, "%.39s", b); snprintf(w[k].bbs, sizeof w[k].bbs, "%.69s", c); k++;
    }
    free(r);
    return k;
}

/* ---- the copy ---- */
int net_up(void) { return N.up; }                           /* set once, before the threads */
int net_on(void) { int v; if (!N.up) return 0; M_LOCK(s_mu); v = N.on; M_UNLOCK(s_mu); return v; }
int net_is(const char *id) { return strlen(id) == 16 && id[0] != 'm'; }      /* ours begin with an m */
void net_live(int on, const char *where)
{
    if (!N.up) return;
    M_LOCK(s_mu); N.live = on; snprintf(N.where, sizeof N.where, "%.20s", net_is(where) ? where : ""); M_UNLOCK(s_mu);
}
int net_changed(void)
{
    static int had;
    int v;
    if (!N.up) return 0;
    M_LOCK(s_mu); v = N.serial; M_UNLOCK(s_mu);
    if (v == had) return 0;
    had = v; return 1;
}
int net_list(Match **all)
{
    int n = 0;
    *all = NULL;
    if (!N.up) return 0;
    M_LOCK(s_mu);
    if (N.n && (*all = malloc(sizeof **all * (size_t)N.n))) { memcpy(*all, N.all, sizeof **all * (size_t)N.n); n = N.n; }
    M_UNLOCK(s_mu);
    return n;
}
int net_get(const char *id, Match *m)
{
    int i, ok = 0;
    if (!N.up) return 0;
    M_LOCK(s_mu); for (i = 0; i < N.n; i++) if (!strcmp(N.all[i].id, id)) { *m = N.all[i]; ok = 1; } M_UNLOCK(s_mu);
    return ok;
}

/* ---- in and out ---- */
static void caller_of(const char *name, char out[65])       /* who they are, for the server: means nothing to anybody else */
{
    char b[200];
    snprintf(b, sizeof b, "anetcheckers-caller|%s", name); hmac_hex(s_cfg.secret, b, strlen(b), out);
}
static char s_old[64];
void net_was(const char *old_name) { snprintf(s_old, sizeof s_old, "%s", old_name); }
int net_start(const char *player)
{
    char name[33], en[80], bbs[140], who[65], *p;
    if (!hub_load_cfg(&s_cfg) || s_cfg.no_match || strlen(s_cfg.secret) < 32) return 0;
    if (s_cfg.match_url[0]) snprintf(s_url, sizeof s_url, "%s", s_cfg.match_url);
    else if (strstr(s_cfg.url, "://scores.a-net.online")) snprintf(s_url, sizeof s_url, "https://chat.a-net.online/v1/match");
    else snprintf(s_url, sizeof s_url, "%s/v1/match", s_cfg.url);
    if (strncmp(s_url, "https://", 8) && strncmp(s_url, "http://127.0.0.1:", 17) && strncmp(s_url, "http://localhost:", 17)) return 0;
    snprintf(name, sizeof name, "%.32s", player);
    for (p = name; *p; p++) if ((unsigned char)*p < 32 || (unsigned char)*p > 126 || strchr("|\\`\"", *p)) *p = ' ';
    if (!name[0] || !hub_json_escape(name, en, sizeof en) || !hub_json_escape(s_cfg.bbs, bbs, sizeof bbs)) return 0;
    caller_of(player, who); if (s_old[0]) caller_of(s_old, s_was);
    snprintf(s_head, sizeof s_head, "\"bbs\":\"%s\",\"game\":\"%s\",\"player\":\"%s\",\"caller\":\"%s\",\"ver\":%d", bbs, HUB_GAME, en, who, VER);
    M_INIT(s_mu); N.up = 1;
#ifdef _WIN32
    { HANDLE h = CreateThread(NULL, 0, look, NULL, 0, NULL); if (h) CloseHandle(h); else N.up = 0; }
#else
    { pthread_t t; if (pthread_create(&t, NULL, look, NULL)) N.up = 0; else pthread_detach(t); }
#endif
    return N.up;
}
void net_stop(void)
{
    long st;
    if (!N.up) return;
    M_LOCK(s_mu); N.quit = 1; N.where[0] = 0; M_UNLOCK(s_mu);
    if (net_on()) free(ask("bye", "", 2500, &st));
    N.up = 0;
}
