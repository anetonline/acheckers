/* ANetCHECKERS -- a game with all its moves: what is saved, listed and taken back. */
#ifndef AK_GAME_H
#define AK_GAME_H
#include "checkers.h"
#define GAME_MOVES 1200                                     /* half moves; a game that gets there is a draw */
typedef struct { CkGame b; char start[CK_FEN_MAX]; int n; CkMove m[GAME_MOVES]; } Game;      /* start: "" for the usual position */
int  game_new(Game *g, const char *start);                  /* 0: not a position */
int  game_play(Game *g, const CkMove *m);
void game_back(Game *g, int plies);
int  game_read(Game *g, const char *moves);                 /* "c3-d4 b6xd4 ", from where it stands; 0: one isn't legal */
CkResult game_result(const Game *g);
const char *game_words(CkResult r);                         /* why it's a draw */
void game_short(const CkMove *m, char out[8]);              /* "c3xg7" */
#endif
