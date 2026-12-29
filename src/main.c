/* ANetCHECKERS -- checkers for BBSes.
 * by StingRay - A-Net Online BBS
 *
 * Entry point: OpenDoors set-up, the main menu and its pages. */
#include "OpenDoor.h"
#include "brain.h"
#include "caps.h"
#include "daily.h"
#include "door.h"
#include "files.h"
#include "hot.h"
#include "lobby.h"
#include "match.h"
#include "net.h"
#include "names.h"
#include "play.h"
#include "points.h"
#include "prefs.h"
#include "radio.h"
#include "scorehub.h"
#include "snd.h"
#include "stage.h"
#include "ui.h"
#include "version.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char s_name[64];

/* ------------------------------------------------------------------ */
/*  Pages                                                              */
/* ------------------------------------------------------------------ */
static void set_music(void) { g_snd.music = g_prefs.music == 1; g_snd.radio = g_prefs.music > 1 ? g_prefs.music - 1 : RADIO_OFF; }
static void next_music(void)                                /* the next one this terminal can play */
{
    do g_prefs.music = (g_prefs.music + 1) % (1 + RADIO_STATIONS); while ((g_prefs.music == 1 && !snd_music_ok()) || (g_prefs.music > 1 && !snd_radio_ok()));
}
/* the song on the radio, in one row */
static void radio_row(int y)
{
    char t[80], b[100];
    snprintf(t, sizeof t, "%s", snd_radio_says());
    scr_fill(2, y, 78, 1, ' ', ATTR(GRAY, BLACK));
    if (t[0]) { snprintf(b, sizeof b, "\xAF %s \xAE", t); scr_center(y, b, ATTR(LGREEN, BLACK)); }
}
static int radio_tick(void) { static char was[80]; const char *t = snd_radio_says(); if (!strcmp(was, t)) return 0; snprintf(was, sizeof was, "%s", t); return 1; }
static int menu_tick(void) { return match_changed() | radio_tick(); }
static void options(void)
{
    static const char HOT[] = "DSMU";
    int sel = 0, k, i;
    for (;;) {
        const char *why = caps_hd_why_not();
        char t[4][70];
        int go = 0;
        snprintf(t[0], sizeof t[0], "Display    %s", caps_color_name(g_prefs.colors));
        snprintf(t[1], sizeof t[1], "Sound      %s", !snd_kind() ? "none on this terminal" : g_prefs.sound ? "on" : "off");
        snprintf(t[2], sizeof t[2], "Music      %s", !snd_music_ok() && !snd_radio_ok() ? "none on this terminal" : g_prefs.music > 1 && snd_radio_ok() ? RADIO_NAME[g_prefs.music - 1] : g_prefs.music == 1 && snd_music_ok() ? "the game's own" : "off");
        snprintf(t[3], sizeof t[3], "Mouse      %s", !term_mouse_ok() ? "none on this terminal" : g_prefs.mouse ? "on" : "off");
        ui_page(" OPTIONS ");
        for (i = 0; i < 4; i++) {
            char b[80];
            snprintf(b, sizeof b, " %c  %-60.60s", HOT[i], t[i]);
            ui_word(8, 6 + i * 2, b, 64, 2, i == sel); hot_area(8, 6 + i * 2, 64, 1, HOT[i]);
        }
        scr_printf(8, 17, ATTR(DGRAY, BLACK), "Your terminal: %.56s", caps_describe());
        if (why) scr_put(8, 18, why, ATTR(YELLOW, BLACK));
        radio_row(20);
        ui_footer("~Up/~Down   ~Enter changes it   ~Q back"); scr_flush();
        g_ui_tick = radio_tick;
        k = ui_key(IDLE_MS);
        if (k == KEY_TICK) continue;
        if (k == KEY_UP) { sel = (sel + 3) % 4; continue; }
        if (k == KEY_DOWN) { sel = (sel + 1) % 4; continue; }
        if (k == KEY_ENTER || k == ' ' || k == KEY_LEFT || k == KEY_RIGHT) go = 1;
        for (i = 0; i < 4; i++) if (k == HOT[i]) { sel = i; go = 1; }
        if (!go) return;
        if (sel == 0) { g_prefs.colors = caps_next_color(g_prefs.colors); caps_set_color(g_prefs.colors); scr_invalidate(); }
        else if (sel == 1) { g_snd.sound = g_prefs.sound = !g_prefs.sound; snd_apply(); }
        else if (sel == 2) { next_music(); set_music(); snd_apply(); snd_music(MUS_MENU); }
        else g_prefs.mouse = !g_prefs.mouse;
        prefs_save(s_name); snd_sfx(SFX_SELECT);
    }
}
/* ------------------------------------------------------------------ */
/*  A new game                                                         */
/* ------------------------------------------------------------------ */
static void new_game(void)
{
    static const char *const ABOUT[] = { "Knows how they move, and not much more.", "Looks a move ahead. Sometimes.", "Sees simple traps and sets a few.",
                                         "Punishes most mistakes.", "A strong club player.", "Gives it everything. Good luck!" };
    static int level = BRAIN_EASY, color = 0, practice = 0, row = 0;
    static const char *const COLOR[] = { "Red", "Black", "Surprise me" }, *const KIND[] = { "For points", "Practice: hints and take-backs, no points" };
    int k, i;
    for (;;) {
        char b[80];
        GameInfo g = { MODE_COMPUTER, 0, 0, CK_RED };
        ui_page(" PLAY THE COMPUTER ");
        scr_put(6, 3, "How strong?", ATTR(LCYAN, BLACK));
        for (i = 0; i < BRAIN_LEVELS; i++) {
            snprintf(b, sizeof b, " %d  %-8s %-45s %3ld points ", i + 1, LEVEL_NAME[i], ABOUT[i], play_worth(i, 0));
            ui_word(6, 5 + i, b, (int)strlen(b), 2, level == i); hot_area(6, 5 + i, 70, 1, '1' + i);
        }
        scr_put(6, 13, "Your side", ATTR(row == 1 ? WHITE : LCYAN, BLACK));
        for (i = 0; i < 3; i++) { static const int X[] = { 18, 25, 34 }, W[] = { 5, 7, 13 }; snprintf(b, sizeof b, " %s ", COLOR[i]); ui_word(X[i], 13, b, W[i], 2, color == i); hot_area(X[i], 13, W[i], 1, "RBS"[i]); }
        scr_put(6, 15, "Game", ATTR(row == 2 ? WHITE : LCYAN, BLACK));
        for (i = 0; i < 2; i++) { static const int X[] = { 18, 32 }, W[] = { 12, 43 }; snprintf(b, sizeof b, " %s ", KIND[i]); ui_word(X[i], 15, b, W[i], 2, practice == i); hot_area(X[i], 15, W[i], 1, "FP"[i]); }
        scr_putc(4, row == 0 ? 5 + level : 11 + row * 2, 0xAF, ATTR(YELLOW, BLACK));
        hot(33, 19, "   Start   ", KEY_ENTER, ATTR(WHITE, BLUE));
        if (save_exists(s_name)) scr_center(21, "This replaces your saved game.", ATTR(LRED, BLACK));
        ui_footer("Arrows choose   ~Enter starts   ~Q back"); scr_flush();
        k = ui_key(IDLE_MS);
        if (k == KEY_NONE || k == 'Q' || k == KEY_ESC) return;
        if (k >= '1' && k < '1' + BRAIN_LEVELS) { level = k - '1'; row = 0; }
        else if (k == 'R' || k == 'B' || k == 'S') { color = k == 'R' ? 0 : k == 'B' ? 1 : 2; row = 1; }
        else if (k == 'F' || k == 'P') { practice = k == 'P'; row = 2; }
        else if (k == KEY_DOWN) { if (row == 0 && level < BRAIN_LEVELS - 1) level++; else if (row < 2) row++; }
        else if (k == KEY_UP) { if (row) row--; else if (level) level--; }
        else if (k == KEY_LEFT || k == KEY_RIGHT) { int d = k == KEY_LEFT ? -1 : 1; if (row == 1) color = (color + 3 + d) % 3; else if (row == 2) practice = !practice; else level = (level + BRAIN_LEVELS + d) % BRAIN_LEVELS; }
        else if (k == KEY_ENTER || k == ' ') {
            g.level = level; g.practice = practice; g.me = color == 0 || (color == 2 && (term_now() ^ (uint64_t)time(NULL)) & 1) ? CK_RED : CK_BLACK;
            play_new(&g); return;
        } else continue;
        snd_sfx(SFX_SELECT);
    }
}

/* ------------------------------------------------------------------ */
/*  The main menu                                                      */
/* ------------------------------------------------------------------ */
typedef struct { int key; const char *text, *about; } Item;
/* what waits in the matches; 1: more than the last time */
static char s_news[60];
static int look(void)
{
    static int had;
    int o, w = match_waiting(s_name, &o), more = w + o > had;
    had = w + o; s_news[0] = 0;
    if (o) snprintf(s_news, sizeof s_news, o == 1 ? "Somebody challenges you! Press M." : "%d callers challenge you! Press M.", o);
    else if (w) snprintf(s_news, sizeof s_news, w == 1 ? "A match waits for you. Press M." : "%d matches wait for you. Press M.", w);
    return more;
}
static void beat(void) { here_beat(s_name, play_where()); }
static void main_menu(void)
{
    static const Item ALL[] = {
        { 'C', "Continue your game", "Right where you left it." }, { 'P', "Play the computer", "Six levels, from Rookie to Master." }, { 'M', "Matches", "Play another caller, here or on another BBS, live or a move a day." }, { 'D', "Daily Challenge", "Find the winning jumps, new every day." }, { 'T', "Two players here", "Taking turns at this keyboard." },
        { 'L', "Leaders", "The best here, and on every BBS." }, { 'O', "Options", "Graphics, sound, music and mouse." }, { 'Q', "Quit", "Back to the BBS." } };
    int sel = 0, fresh = 1, k, i;
    snd_music(MUS_MENU);
    while (term_online()) {
        Item m[8];
        int n = 0, rows, saved = save_exists(s_name), go = 0;
        for (i = saved ? 0 : 1; i < 8; i++) m[n++] = ALL[i];
        rows = (n + 1) / 2;
        if (sel >= n) sel = n - 1;
        if (fresh) { ui_forget(); st_still(PIC_TITLE, 13); fresh = 0; }
        hot_clear();
        scr_fill(1, 14, 80, 10, ' ', ATTR(GRAY, BLACK));
        for (i = 0; i < n; i++) {
            char b[40];
            int x = i / rows ? 43 : 12, y = 16 + i % rows;
            snprintf(b, sizeof b, "  %-24s", m[i].text);
            ui_word(x, y, b, 26, 4, i == sel); hot_area(x, y, 26, 1, m[i].key);
        }
        look(); scr_center(14, s_news, ATTR(YELLOW, BLACK));
        scr_center(21, m[sel].about, ATTR(LCYAN, BLACK)); radio_row(23);
        ui_footer("Arrows and ~Enter, a letter, or a click"); scr_put(73, 24, "v" CHECKERS_VERSION, ATTR(DGRAY, BLACK));
        scr_flush();
        g_ui_tick = menu_tick;
        k = ui_key(IDLE_MS);
        if (k == KEY_TICK) { if (look()) snd_sfx(SFX_TURN); continue; }
        if (k == KEY_NONE) return;
        if (k == KEY_UP) sel = (sel + n - 1) % n;
        else if (k == KEY_DOWN) sel = (sel + 1) % n;
        else if (k == KEY_LEFT) sel = sel >= rows ? sel - rows : sel;
        else if (k == KEY_RIGHT) sel = sel < rows && sel + rows < n ? sel + rows : sel;
        else if (k == KEY_ENTER || k == ' ') { k = m[sel].key; go = 1; }
        else { for (i = 0; i < n; i++) if (m[i].key == k) { sel = i; go = 1; } if (k == KEY_ESC) k = 'Q', go = 1; if (!go) continue; }
        snd_sfx(SFX_SELECT);
        if (!go) continue;
        if (k == 'Q') return;
        if (k == 'C') play_saved();
        else if (k == 'P') new_game();
        else if (k == 'M') lobby(s_name);
        else if (k == 'D') play_daily();
        else if (k == 'L') leaders(s_name, 0);
        else if (k == 'O') options();
        else if (k == 'T') {
            GameInfo g = { MODE_TWO, 0, 1, CK_RED };
            if (saved) {
                ui_page(" TWO PLAYERS "); scr_center(9, "This replaces your saved game.", ATTR(LRED, BLACK));
                hot(30, 12, "  Start  ", KEY_ENTER, ATTR(WHITE, BLUE)); hot(43, 12, "  Back  ", 'Q', ATTR(WHITE, BLUE));
                ui_footer("~Enter starts   ~Q back"); scr_flush();
                do k = ui_key(IDLE_MS); while (k != KEY_NONE && k != KEY_ENTER && k != 'Q' && k != KEY_ESC);
                if (k == KEY_ENTER) play_new(&g);
            } else play_new(&g);
        }
        fresh = 1; sel = 0;
    }
}

/* ------------------------------------------------------------------ */
/*  In and out                                                         */
/* ------------------------------------------------------------------ */
static int name_used(const char *n) { return save_exists(n) || points_has(n) || match_has(n); }
static void name_moved(const char *from, const char *to) { save_rename(from, to); daily_rename(from, to); match_rename(from, to); points_rename(from, to); net_was(from); }
static void before_exit(void)                               /* a dropped line and an expired time limit come here too */
{
    here_gone(s_name); net_stop();
    snd_stop();
    caps_stop();
    term_shutdown();
}
int main(int argc, char *argv[])
{
    int i;
    if (argc == 2 && !strcmp(argv[1], "--version")) { printf("ANetCHECKERS %s\n", CHECKERS_VERSION); return 0; }
    go_home(argc, argv);
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);                               /* a hang-up reads as lost carrier, it doesn't kill the door */
#endif
    make_dir("data");
    if ((i = hub_cli(argc, argv)) >= 0) return i;
    fix_drop_file(argc, argv);
    od_parse_cmd_line(argc, argv);
    od_control.od_disable |= DIS_NAME_PROMPT | DIS_BPS_SETTING;
    snprintf(od_control.od_prog_name, sizeof od_control.od_prog_name, "ANetCHECKERS");
    snprintf(od_control.od_prog_version, sizeof od_control.od_prog_version, "%s", CHECKERS_VERSION);
    od_init();
    drop_cleanup();
    { FILE *f = fopen(".anetcheckers-maintenance", "r"); if (f) { fclose(f); od_printf("ANetCHECKERS is being updated. Please try again shortly.\n\r"); od_exit(0, FALSE); return 0; } }
    od_control.od_page_pausing = FALSE;
    od_control.od_inactivity = 0;                           /* our own idle timers */
    od_set_statusline(STATUS_NONE);
    match_import();                                         /* before any renaming */
    { NamesHooks h = { "ANetCHECKERS", name_used, name_moved }; names_choose(&h, s_name, sizeof s_name); }
    od_control.od_before_exit = before_exit;
    prefs_load(s_name);
    term_init();
    caps_detect();
    caps_start();
    caps_set_color(g_prefs.colors);
    g_snd.sound = g_prefs.sound; set_music();
    snd_start();
    hub_spawn_sync();
    net_start(s_name);
    play_start(s_name); g_ui_beat = beat;
    main_menu();
    if (term_online()) { ui_forget(); snd_music(MUS_NONE); scr_clear(ATTR(GRAY, BLACK)); scr_center(11, "Thanks for playing ANetCHECKERS!", ATTR(YELLOW, BLACK)); scr_flush(); term_sleep(700); scr_clear(ATTR(GRAY, BLACK)); scr_flush(); }
    hub_spawn_sync();
    od_exit(0, FALSE);
    return 0;
}
