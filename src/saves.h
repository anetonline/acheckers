/* ANetCHECKERS -- a player's unfinished game, data/saves/<name>.sav.  Written after
 * every move, so a dropped call loses nothing.  Reads the 1.0.x saves. */
#ifndef AK_SAVES_H
#define AK_SAVES_H
#include "game.h"
enum { MODE_COMPUTER, MODE_TWO, MODE_DAILY, MODE_MATCH };
typedef struct { int mode, level, practice; char me; } GameInfo;
int  save_load(const char *player, Game *g, GameInfo *info);           /* 0: none, or damaged */
int  save_put(const char *player, const Game *g, const GameInfo *info);
void save_drop(const char *player);
int  save_exists(const char *player);
void save_rename(const char *from, const char *to);
extern const char *const LEVEL_NAME[];
#endif
