/* ANetCHECKERS -- the computer player. */
#ifndef AK_BRAIN_H
#define AK_BRAIN_H
#include "checkers.h"
enum { BRAIN_ROOKIE, BRAIN_EASY, BRAIN_MEDIUM, BRAIN_HARD, BRAIN_EXPERT, BRAIN_MASTER, BRAIN_LEVELS };
typedef struct { int score, depth; long nodes; } BrainNote;      /* score: hundredths of a man, for the side to move */
/* The move for the side to move; 0 if there is none.  poll: called now and
 * then while it thinks; when it returns 1 the best move so far has to do.
 * max_ms: the longest it may take. */
int brain_move(const CkGame *g, int level, unsigned seed, int max_ms, int (*poll)(void), CkMove *out, BrainNote *note);
int brain_eval(const CkGame *g);                     /* a quick look, for the side to move */
#define BRAIN_WIN 30000                              /* minus the half moves until it */
#endif
