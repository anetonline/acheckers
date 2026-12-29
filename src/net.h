/* ANetCHECKERS -- matches with callers of other BBSes, kept by the A-Net match
 * server (hub/match_hub.py).  A thread fetches this caller's matches now and
 * then, at once while one is on the screen; the game reads the copy kept here.
 * What the caller does goes out right away, and the answer is waited for: the
 * server's word is what counts.  match.c uses it: nothing else has to know
 * where a match is played, but for the BBS's name. */
#ifndef AK_NET_H
#define AK_NET_H
#include "match.h"
typedef struct { char key[24], name[40], bbs[70]; int here; } NetWho;
void net_was(const char *old_name);                         /* before net_start: they had another name */
int  net_start(const char *player);                         /* 0: this BBS has no hub identity, or doesn't want it */
void net_stop(void);                                        /* says goodbye; waits a moment at most */
int  net_on(void);                                          /* the server answered last time */
int  net_up(void);                                          /* it's set up, whether it answers or not */
void net_live(int on, const char *where);                   /* on: looking at matches, news at once; where: the match on the screen, or "" */
int  net_changed(void);                                     /* 1: not as at the last call */
int  net_is(const char *id);                                /* a match of ours? */
int  net_list(Match **all);                                 /* a copy; free it */
int  net_get(const char *id, Match *m);
int  net_people(NetWho *w, int max);                        /* asks: a second or so; -1: no answer */
int  net_do(const char *op, const char *id, const char *more);      /* 1 done, 0 refused, -1 no answer; more: JSON from its comma on */
#endif
