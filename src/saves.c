/* ANetCHECKERS -- unfinished games.  See saves.h. */
#include "saves.h"
#include "brain.h"
#include "files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
const char *const LEVEL_NAME[] = { "Rookie", "Easy", "Medium", "Hard", "Expert", "Master" };

static void path_of(const char *player, char *out, size_t n)       /* the same names 1.0.x used */
{
    char safe[64];
    safe_file_name(player, safe, sizeof safe);
    snprintf(out, n, "data/saves/%s.sav", safe);
}
int save_put(const char *player, const Game *g, const GameInfo *info)
{
    char path[128], tmp[140], pos[CK_FEN_MAX], t[64];
    FILE *f;
    int i, ok;
    make_dir("data"); make_dir("data/saves");
    path_of(player, path, sizeof path); snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (!(f = fopen(tmp, "w"))) return 0;
    ck_save(&g->b, pos, sizeof pos);
    fprintf(f, "ANETCHECKERS 2\nplayer=%s\npos=%s\ncolor=%c\nlevel=%d\nmode=%s\npractice=%d\n", player, pos, info->me, info->level, info->mode == MODE_TWO ? "two" : "computer", info->practice);
    if (g->start[0]) fprintf(f, "start=%s\n", g->start);
    fprintf(f, "moves=");
    for (i = 0; i < g->n; i++) { ck_move_text(&g->m[i], t, sizeof t); fprintf(f, "%s ", t); }
    fprintf(f, "\nend=1\n");
    ok = !ferror(f);
    if (fclose(f) || !ok) { remove(tmp); return 0; }
    return replace_file(tmp, path);
}
int save_load(const char *player, Game *g, GameInfo *info)
{
    static char line[GAME_MOVES * 40 + 64], moves[GAME_MOVES * 40 + 64];
    static Game t;
    char path[128], who[80] = "", pos[CK_FEN_MAX] = "", start[CK_FEN_MAX] = "", now[CK_FEN_MAX];
    GameInfo m = { MODE_COMPUTER, BRAIN_EASY, 0, CK_RED };
    int old, end = 0;
    FILE *f;
    path_of(player, path, sizeof path);
    if (!(f = fopen(path, "r"))) return 0;
    if (!fgets(line, sizeof line, f) || strncmp(line, "ANETCHECKERS ", 13)) { fclose(f); return 0; }
    old = line[13] == '1'; moves[0] = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "player=", 7)) snprintf(who, sizeof who, "%.79s", line + 7);
        else if (!strncmp(line, "pos=", 4)) snprintf(pos, sizeof pos, "%.47s", line + 4);
        else if (!strncmp(line, "start=", 6)) snprintf(start, sizeof start, "%.47s", line + 6);
        else if (!strncmp(line, "color=", 6)) m.me = line[6] == 'b' ? CK_BLACK : CK_RED;
        else if (!strncmp(line, "level=", 6)) m.level = atoi(line + 6);
        else if (!strncmp(line, "mode=", 5)) m.mode = strcmp(line + 5, "two") ? MODE_COMPUTER : MODE_TWO;
        else if (!strncmp(line, "practice=", 9)) m.practice = line[9] == '1';
        else if (!strncmp(line, "moves=", 6)) memcpy(moves, line + 6, strlen(line + 6) + 1);
        else if (!strcmp(line, "end=1")) end = 1;
    }
    fclose(f);
    if (strcmp(who, player)) return 0;                      /* not this player's file */
    if (old) m.level = m.level == 2 ? BRAIN_HARD : m.level == 1 ? BRAIN_MEDIUM : BRAIN_EASY;      /* 1.0.x had three */
    if (m.level < 0 || m.level >= BRAIN_LEVELS) m.level = BRAIN_EASY;
    if (old || !end) { if (!pos[0] || !game_new(&t, pos)) return 0; }      /* only the position */
    else {                                                  /* play them again: the game with its history */
        if (!game_new(&t, start) || !game_read(&t, moves)) return 0;
        ck_save(&t.b, now, sizeof now);
        if (strcmp(now, pos)) return 0;
    }
    *g = t; *info = m;
    return 1;
}
void save_drop(const char *player) { char p[128]; path_of(player, p, sizeof p); remove(p); }
int save_exists(const char *player) { static Game g; GameInfo i; return save_load(player, &g, &i); }
void save_rename(const char *from, const char *to)
{
    static Game g;
    GameInfo i;
    if (strcmp(from, to) && save_load(from, &g, &i) && !save_exists(to) && save_put(to, &g, &i)) save_drop(from);
}
