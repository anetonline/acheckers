/* ANetCHECKERS -- a player's unfinished game, data/saves/<name>.sav.  Written after
 * every move, so a dropped call loses nothing.  Reads the 1.0.x saves. */
#ifndef AK_SAVES_H
#define AK_SAVES_H
#include "game.h"
enum { MODE_COMPUTER, MODE_TWO, MODE_DAILY, MODE_MATCH };
typedef struct { int mode, level, practice; char me; } GameInfo;
int  save_load(const char *player, Game *g, GameInfo *info);           /* 0: none, or damaged */
int  save_take(const char *player, Game *g, GameInfo *info);           /* to play on: from now on it is this session's, and no other's */
void save_fresh(void);                                                 /* the next save_put begins a new game, over whatever is there */
int  save_put(const char *player, const Game *g, const GameInfo *info);   /* 1; 0: disk trouble; -1: a newer session has it */
int  save_end(const char *player);                                     /* the game is over: 1 it was this session's; 0: no points for it here */
int  save_exists(const char *player);
void save_rename(const char *from, const char *to);
extern const char *const LEVEL_NAME[];
#endif
