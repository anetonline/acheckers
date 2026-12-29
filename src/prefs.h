/* ANetCHECKERS -- each player's settings (data/players/). */
#ifndef AK_PREFS_H
#define AK_PREFS_H
/* music: 0 none, 1 the game's, 2 A-Net Radio, 3 its Mystery Theatre */
typedef struct { int colors, sound, music, mouse; } Prefs;
extern Prefs g_prefs;
void prefs_load(const char *name);
void prefs_save(const char *name);
#endif
