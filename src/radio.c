/* ANetCHECKERS -- A-Net Radio: fetching it.  See radio.h. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE) && !defined(__APPLE__) && !defined(__FreeBSD__)
#define _POSIX_C_SOURCE 200809L
#endif
#include "radio.h"
#include "scorehub.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static CRITICAL_SECTION s_mu;
#define M_INIT() InitializeCriticalSection(&s_mu)
#define M_LOCK() EnterCriticalSection(&s_mu)
#define M_UNLOCK() LeaveCriticalSection(&s_mu)
static void nap(int ms) { Sleep((DWORD)ms); }
#else
#include <pthread.h>
static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;
#define M_INIT() ((void)0)
#define M_LOCK() pthread_mutex_lock(&s_mu)
#define M_UNLOCK() pthread_mutex_unlock(&s_mu)
static void nap(int ms) { struct timespec t; t.tv_sec = ms / 1000; t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }
#endif
#define AHEAD 3
const char *const RADIO_NAME[RADIO_STATIONS] = { "off", "A-Net Radio", "Mystery Theatre" };
static const char *const PATH[RADIO_STATIONS] = { "", "music", "theatre" };
static char s_url[200];
static int s_station, s_n, s_started, s_fails;
static struct { char *data, title[72]; } s_piece[AHEAD];

int radio_ok(void)
{
    static int known = -1;
    FILE *f;
    if (known >= 0) return known;
    snprintf(s_url, sizeof s_url, "https://radio.a-net.online/doors");
    if ((f = fopen("hub/radio.txt", "r"))) {
        char line[200];
        if (fgets(line, sizeof line, f)) { line[strcspn(line, " \t\r\n")] = 0; if (line[0]) snprintf(s_url, sizeof s_url, "%s", line); }
        fclose(f);
    }
    return known = !strncmp(s_url, "https://", 8) || !strncmp(s_url, "http://127.0.0.1:", 17) || !strncmp(s_url, "http://localhost:", 17);
}
#ifdef _WIN32
static DWORD WINAPI worker(LPVOID arg)
#else
static void *worker(void *arg)
#endif
{
    long long last = 0;
    int was = 0;
    (void)arg;
    for (;;) {
        char url[260], *r, *data, *tab;
        long st = 0;
        int station, n, ok = 0;
        M_LOCK(); station = s_station; n = s_n; M_UNLOCK();
        if (station != was) { was = station; last = 0; }
        if (!station || n >= AHEAD) { nap(100); continue; }
        snprintf(url, sizeof url, "%s/%s/after/%lld", s_url, PATH[station], last);
        r = hub_http(url, NULL, NULL, &st);
        if (r && st == 200 && (data = strchr(r, '\n')) && (tab = strchr(r, '\t')) && tab < data) {
            size_t len = strspn(data + 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=");
            if (len > 1000 && !data[1 + len]) {             /* nothing but base64 may go to the caller's terminal */
                int i;
                *data = *tab = 0; last = atoll(r); ok = 1;
                for (i = 1; tab[i]; i++) if ((unsigned char)tab[i] < 32 || (unsigned char)tab[i] > 126) tab[i] = ' ';
                M_LOCK();
                if (s_station == station && s_n < AHEAD && (s_piece[s_n].data = malloc(len + 1))) {
                    memcpy(s_piece[s_n].data, data + 1, len + 1); snprintf(s_piece[s_n].title, sizeof s_piece[s_n].title, "%.71s", tab + 1); s_n++;
                }
                M_UNLOCK();
            }
        }
        free(r);
        M_LOCK(); s_fails = ok || st == 204 ? 0 : s_fails + 1; n = s_fails; M_UNLOCK();
        if (n) nap(n < 6 ? n * 1000 : 6000);
    }
#ifndef _WIN32
    return NULL;
#endif
}
void radio_tune(int station)
{
    if (!radio_ok()) return;
    if (!s_started) {
        if (!station) return;
        M_INIT(); s_station = station; s_started = 1;
#ifdef _WIN32
        { HANDLE h = CreateThread(NULL, 0, worker, NULL, 0, NULL); if (h) CloseHandle(h); }
#else
        { pthread_t t; if (!pthread_create(&t, NULL, worker, NULL)) pthread_detach(t); }
#endif
        return;
    }
    M_LOCK();
    if (station != s_station) { while (s_n) free(s_piece[--s_n].data); s_station = station; s_fails = 0; }
    M_UNLOCK();
}
char *radio_piece(char title[72])
{
    char *p = NULL;
    if (!s_started) return NULL;
    M_LOCK();
    if (s_n) { p = s_piece[0].data; memcpy(title, s_piece[0].title, 72); s_n--; memmove(s_piece, s_piece + 1, sizeof s_piece[0] * (size_t)s_n); }
    M_UNLOCK();
    return p;
}
int radio_waiting(void) { int n; if (!s_started) return 0; M_LOCK(); n = s_n; M_UNLOCK(); return n; }
int radio_silent(void) { int n; if (!s_started) return 0; M_LOCK(); n = s_fails; M_UNLOCK(); return n >= 3; }
