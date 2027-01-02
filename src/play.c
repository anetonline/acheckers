/* ANetCHECKERS -- a game on the board: against the computer, or two players at
 * one keyboard.  See play.h. */
#include "play.h"
#include "board.h"
#include "brain.h"
#include "caps.h"
#include "daily.h"
#include "hot.h"
#include "match.h"
#include "net.h"
#include "points.h"
#include "prefs.h"
#include "scorehub.h"
#include "snd.h"
#include "stage.h"
#include "ui.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static Game g;
static GameInfo s_info;
static char s_player[64];
static int s_flip, s_pick = -1, s_cur = -1, s_from = -1, s_to = -1, s_hint_a = -1, s_hint_b = -1;      /* squares */
static signed char s_hop[CK_MAX_PATH];                      /* a jump the player is picking step by step */
static int s_hops;
static char s_typed[24], s_note[120];
static uint8_t s_note_color;
static Match s_match;                                       /* the match on the board; s_side: 0 Red, 1 Black */
static DailyRow s_day, s_day_was;                                      /* the Daily Challenge, as far as it went */
static char s_shot[8][32];                                  /* today's answer: ours, theirs, ours ... */
static int s_shots;
static int s_side, s_there;                                 /* s_there: the other one is looking at it too */
static int (*s_tick)(void);                                 /* what to look out for while the player thinks */
static int s_queued, s_scroll;                              /* a key pressed while the computer thought; moves scrolled back */

void play_start(const char *player) { snprintf(s_player, sizeof s_player, "%s", player); }
long play_worth(int level, int draw) { return points_value_computer(level, draw ? OUTCOME_DRAW : OUTCOME_WIN); }
const char *play_where(void) { return s_info.mode == MODE_MATCH ? s_match.id : ""; }
static int s_taken;                                         /* this player has gone on with it in a newer session */
static void keep(void) { if (save_put(s_player, &g, &s_info) < 0) s_taken = 1; }
static int day_keep(const DailyRow *r) { int k = daily_put(&s_day_was, r); if (k < 0) s_taken = 1; return k; }
static void elsewhere(void)
{
    if (!term_online()) return;
    ui_page(" ON ANOTHER NODE ");
    scr_center(9, "You came in again, and this game went with you.", ATTR(YELLOW, BLACK));
    scr_center(11, "Nothing is lost: go on with it there, or from the main menu here.", ATTR(GRAY, BLACK));
    ui_footer("Any key or a click goes back"); hot_area(1, 1, 80, 24, KEY_ESC); scr_flush();
    ui_key(IDLE_MS);
}
static int my_turn(void) { return s_info.mode == MODE_TWO || g.b.turn == s_info.me; }
static void note(uint8_t color, const char *t) { snprintf(s_note, sizeof s_note, "%s", t); s_note_color = color; }
static void let_go(void) { s_pick = -1; s_hops = 0; }

/* ------------------------------------------------------------------ */
/*  What's beside the board                                            */
/* ------------------------------------------------------------------ */
static const char *name_of(char color)
{
    static char b[40];
    if (s_info.mode == MODE_MATCH) return s_match.name[color == CK_BLACK];
    if (s_info.mode == MODE_TWO) return color == CK_RED ? "Red" : "Black";
    if (color == s_info.me) return s_player;
    snprintf(b, sizeof b, "Computer (%s)", LEVEL_NAME[s_info.level]);
    return b;
}
/* a player's line, and under it the checkers they have taken */
static void side_player(int y, char color, int below)
{
    int x = board_side_x(), w = board_side_w(), i, k, n = 0, men, kings, lit = g.b.turn == color && game_result(&g) == CK_ONGOING;
    uint8_t a = lit ? ATTR(WHITE, BLUE) : ATTR(GRAY, BLACK);
    char b[40];
    scr_fill(x, y, w, 1, ' ', a);
    scr_putc(x, y, 0xDB, ATTR(color == CK_RED ? LRED : DGRAY, lit ? BLUE : BLACK));
    if (s_info.mode == MODE_MATCH && s_match.net && color != s_info.me) snprintf(b, sizeof b, "%.*s, %.*s", w > 24 ? 13 : 8, name_of(color), w - 7 - (int)strlen(name_of(color)) > 6 ? w - 9 - (int)strlen(name_of(color)) : 6, s_match.bbs[color == CK_BLACK]);
    else snprintf(b, sizeof b, "%.*s", w - 2, name_of(color));
    scr_put(x + 2, y, b, a);
    if (s_info.mode == MODE_MATCH && color != s_info.me && s_there) scr_put(x + w - 5, y, " here", lit ? ATTR(LGREEN, BLUE) : ATTR(LGREEN, BLACK));
    y += below ? 1 : -1;
    scr_fill(x, y, w, 1, ' ', ATTR(GRAY, BLACK));
    for (i = 0; i < g.n; i++) if ((g.n - i) % 2 == (g.b.turn != color)) for (k = 0; k < g.m[i].n_caps && n < 12; k++) scr_putc(x + 2 + n++, y, 0xFE, ATTR(color == CK_RED ? DGRAY : LRED, BLACK));
    ck_count(&g.b, color, &men, &kings);
    snprintf(b, sizeof b, kings ? "%d+%dK" : "%d", men, kings); scr_put(x + w - (int)strlen(b), y, b, ATTR(BROWN, BLACK));
}
static void lines(void)
{
    int x = board_side_x(), w = board_side_w(), i;
    for (i = 0; i < w; i++) { scr_putc(x + i, 3, 0xC4, ATTR(BROWN, BLACK)); scr_putc(x + i, 17, 0xC4, ATTR(BROWN, BLACK)); scr_putc(x + i, 21, 0xC4, ATTR(BROWN, BLACK)); }
}
static void side(void)
{
    int x = board_side_x(), w = board_side_w(), y, first, col = w > 24 ? 13 : 8, black = (g.n % 2 == 0) == (g.b.turn == CK_BLACK), moves = (g.n + black + 1) / 2;
    char top = s_flip ? CK_RED : CK_BLACK, bottom = s_flip ? CK_BLACK : CK_RED;      /* black: Black moved first (a set-up position) */
    side_player(1, top, 1); side_player(23, bottom, 0); lines();
    scr_fill(x, 4, w, 13, ' ', ATTR(GRAY, BLACK));
    if (s_scroll > moves - 13) s_scroll = moves > 13 ? moves - 13 : 0;
    if (s_scroll < 0) s_scroll = 0;
    first = moves - 13 - s_scroll; if (first < 0) first = 0;
    for (y = 0; y < 13 && first + y < moves; y++) {
        int h = (first + y) * 2 - black, k;
        scr_printf(x, 4 + y, ATTR(DGRAY, BLACK), "%3d", first + y + 1);
        for (k = 0; k < 2; k++) if (h + k >= 0 && h + k < g.n) {
            char t[8], b[24];
            game_short(&g.m[h + k], t);
            if (g.m[h + k].n_caps > 1 && w > 24) snprintf(b, sizeof b, "%s x%d", t, g.m[h + k].n_caps); else snprintf(b, sizeof b, "%s", t);
            scr_put(x + 4 + k * col, 4 + y, b, h + k == g.n - 1 ? ATTR(YELLOW, BLACK) : ATTR(GRAY, BLACK));
        }
    }
    if (moves > 13) scr_put(x + w - 12, 17, s_scroll ? " PgUp  PgDn " : " PgUp: more ", ATTR(GRAY, BLACK));
    ui_wrap(x, 18, w, 2, s_note, s_note_color);
    scr_fill(x, 20, w, 1, ' ', ATTR(GRAY, BLACK));
    if (s_typed[0]) scr_printf(x, 20, ATTR(WHITE, BLACK), "Move: %s_", s_typed);
    else if (s_cur >= 0 && ck_is_dark(s_cur)) {             /* what the cursor is on */
        char at[3], c = g.b.sq[s_cur];
        ck_square_name(s_cur, at);
        scr_printf(x, 20, ATTR(BROWN, BLACK), c ? "%s %s%s" : "%s", at, c == 'r' || c == 'R' ? "red" : "black", c == 'R' || c == 'B' ? " king" : "");
    }
}
static const char *date_words(long day)
{
    static const char *const M[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    static char b[40];
    snprintf(b, sizeof b, "%s %ld, %ld", M[(day / 100 % 100 + 11) % 12], day % 100, day / 10000);
    return b;
}
static void side_daily(void)
{
    int x = board_side_x(), w = board_side_w(), i;
    char b[80];
    scr_fill(x, 1, w, 23, ' ', ATTR(GRAY, BLACK)); lines();
    scr_put(x, 1, "TODAY'S CHALLENGE", ATTR(YELLOW, BLACK)); scr_put(x, 2, date_words(s_day.day), ATTR(GRAY, BLACK));
    if (s_day.step < PUZZLES) {
        snprintf(b, sizeof b, "Puzzle %d of %d", s_day.step + 1, PUZZLES); scr_put(x, 4, b, ATTR(LCYAN, BLACK));
        scr_putc(x, 6, 0xDB, ATTR(s_info.me == CK_RED ? LRED : DGRAY, BLACK));
        snprintf(b, sizeof b, "%s to move", s_info.me == CK_RED ? "Red" : "Black"); scr_put(x + 2, 6, b, ATTR(WHITE, BLACK));
        snprintf(b, sizeof b, "Win in %d moves: give, then take!", (s_shots + 1) / 2); ui_wrap(x, 8, w, 2, b, ATTR(WHITE, BLACK));
        scr_put(x, 11, "Tries left", ATTR(GRAY, BLACK));
        for (i = 0; i < 3; i++) scr_putc(x + 11 + i * 2, 11, 0xFE, ATTR(i < 3 - s_day.tries ? LGREEN : DGRAY, BLACK));
        for (i = 0; i < g.n && i < 8; i++) { char t[8]; game_short(&g.m[i], t); scr_put(x + i % 2 * 8, 13 + i / 2, t, i % 2 ? ATTR(GRAY, BLACK) : ATTR(YELLOW, BLACK)); }
    }
    ui_wrap(x, 18, w, 2, s_note, s_note_color);
    if (s_typed[0]) scr_printf(x, 20, ATTR(WHITE, BLACK), "Move: %s_", s_typed);
    scr_printf(x, 23, ATTR(LGREEN, BLACK), "Score %ld", s_day.score);
}
/* does this move begin with what the player has picked so far? */
static int follows(const CkMove *m) { return m->from == s_pick && m->n_path > s_hops && !memcmp(m->path, s_hop, (size_t)s_hops); }
static void draw(void)
{
    unsigned char m[64];
    CkMove l[CK_MAX_MOVES];
    int i, n = my_turn() && game_result(&g) == CK_ONGOING ? ck_moves(&g.b, l, CK_MAX_MOVES) : 0;
    memset(m, 0, sizeof m);
    if (s_from >= 0) { m[s_from] |= MK_LAST; m[s_to] |= MK_LAST; }
    for (i = 0; i < n; i++) {
        if (s_pick < 0 && l[i].n_caps) m[(int)l[i].from] |= MK_CAN;      /* a jump has to be taken: these can */
        if (s_pick >= 0 && follows(&l[i])) m[(int)l[i].path[s_hops]] |= MK_DOT;
    }
    if (s_pick >= 0) { m[s_pick] |= MK_PICK; for (i = 0; i < s_hops; i++) m[(int)s_hop[i]] |= MK_PICK; }
    if (s_hint_a >= 0) { m[s_hint_a] |= MK_HINT; m[s_hint_b] |= MK_HINT; }
    if (s_cur >= 0) m[s_cur] |= MK_CURSOR;
    board_set(g.b.sq, m);
    if (s_info.mode == MODE_DAILY) side_daily(); else side();
    scr_flush();
}
static void footer(void)
{
    int help = s_info.practice || s_info.mode == MODE_TWO;
    if (s_info.mode == MODE_MATCH && s_pick < 0) { ui_footer(my_turn() ? "Click, arrows, or type c3d4   ~Say   ~View   ~Menu   ~Leave" : "~Say something   ~View other side   ~Menu   ~Leave"); return; }
    if (s_info.mode == MODE_DAILY && s_pick < 0) { ui_footer("Click, arrows, or type c3d4   ~View other side   ~Leave"); return; }
    ui_footer(s_pick >= 0 ? "Click or arrows and ~Enter to place it   ~Esc puts it back"
              : help && s_info.mode == MODE_COMPUTER ? "~? hint   ~Take back   ~View other side   ~Menu   ~Leave"
              : help ? "Click, or type c3d4   ~Take back   ~View other side   ~Menu   ~Leave" : "Click, arrows, or type c3d4   ~View other side   ~Menu   ~Leave");
}
static void open_board(void) { ui_forget(); board_open(s_flip); g_ui_raw_click = 1; footer(); draw(); }

/* ------------------------------------------------------------------ */
/*  Moves                                                              */
/* ------------------------------------------------------------------ */
static void last_marks(void)
{
    s_from = s_to = s_hint_a = s_hint_b = -1; s_scroll = 0; let_go();
    if (g.n) { const CkMove *m = &g.m[g.n - 1]; s_from = m->from; s_to = m->path[m->n_path - 1]; }
}
static void make(const CkMove *mv)
{
    CkMove m = *mv;
    int i, at = m.from;
    let_go(); s_hint_a = s_hint_b = -1; s_typed[0] = 0; s_cur = -1;
    draw();
    for (i = 0; i < m.n_path; i++) {
        board_hop(at, m.path[i], i < m.n_caps ? m.caps[i] : -1); at = m.path[i];
        snd_sfx(m.n_caps ? SFX_TAKE : SFX_MOVE);
    }
    game_play(&g, &m); last_marks();
    if (s_info.mode == MODE_COMPUTER || s_info.mode == MODE_TWO) keep();
    if (m.crowns) snd_sfx(SFX_CROWN);
}
/* asks in the side panel; 0: no */
static int ask(const char *q, const char *keys)
{
    int x = board_side_x(), i, k;
    g_ui_hover = NULL; g_ui_tick = NULL; s_cur = -1;
    snd_sfx(SFX_PICK);
    note(ATTR(WHITE, BLACK), q); s_typed[0] = 0; draw();
    for (i = 0; keys[i]; i++) { char b[8]; snprintf(b, sizeof b, " %c ", keys[i]); hot(x + 1 + i * 5, 20, b, (unsigned char)keys[i], ATTR(YELLOW, BLUE)); }
    ui_footer("Press a key or click   ~Esc never mind"); scr_flush();
    for (;;) {
        k = ui_key(IDLE_MS);
        if (k == KEY_CLICK) continue;
        if (k == KEY_ENTER) k = (unsigned char)keys[0];
        if (k == KEY_NONE || k == KEY_ESC || strchr(keys, k)) break;
    }
    hot_clear(); note(ATTR(GRAY, BLACK), ""); footer();
    return k == KEY_NONE || k == KEY_ESC ? 0 : k;
}
/* a square was clicked or chosen: 1 = *m is a move */
static int touch(int sq, CkMove *m)
{
    CkMove l[CK_MAX_MOVES];
    int n = ck_moves(&g.b, l, CK_MAX_MOVES), i, next = 0, end = 0, a = -1, b = -1, can = 0;
    char c = g.b.sq[sq];
    if (s_pick >= 0) {
        for (i = 0; i < n; i++) if (follows(&l[i])) {
            if (l[i].path[s_hops] == sq) { next++; a = i; }
            if (l[i].path[l[i].n_path - 1] == sq) { end++; b = i; }
        }
        if (next == 1 || (!next && end == 1)) { *m = l[next ? a : b]; return 1; }
        if (next) { s_hop[s_hops++] = (signed char)sq; note(ATTR(LCYAN, BLACK), "And then? It can jump on."); snd_sfx(SFX_PICK); return 0; }
        if (end) { note(ATTR(LCYAN, BLACK), "Two ways there: click each square."); snd_sfx(SFX_BAD); return 0; }
    }
    if (s_pick == sq) { let_go(); snd_sfx(SFX_PICK); return 0; }
    if (c && tolower((unsigned char)c) == g.b.turn) {
        for (i = 0; i < n; i++) if (l[i].from == sq) can = 1;
        let_go();
        if (can) { s_pick = sq; note(ATTR(GRAY, BLACK), ""); snd_sfx(SFX_PICK); return 0; }
        note(ATTR(LRED, BLACK), n && l[0].n_caps ? "You have to jump! See the corners." : "That one has no move right now.");
    } else if (s_pick >= 0) { let_go(); note(ATTR(LRED, BLACK), n && l[0].n_caps ? "It has to jump: see the dots." : "It can't go there."); }
    else note(ATTR(GRAY, BLACK), c ? "That one isn't yours." : "Pick one of your checkers first.");
    snd_sfx(SFX_BAD);
    return 0;
}
static int typed(CkMove *m, int entered)
{
    CkMove l[CK_MAX_MOVES];
    int r = ck_parse(&g.b, s_typed, m), n;
    if (!entered) {                                         /* c3d4 goes at once; a jump may go on */
        if (strlen(s_typed) != 4 || !isdigit((unsigned char)s_typed[1]) || !isdigit((unsigned char)s_typed[3])) return 0;
        n = ck_moves(&g.b, l, CK_MAX_MOVES);
        if (r != 1 && n && l[0].n_caps) { int i, a = ck_square(s_typed + 2); for (i = 0; i < n; i++) if (l[i].path[0] == a) return 0; }
    }
    if (r == 1) return 1;
    s_typed[0] = 0; snd_sfx(SFX_BAD);
    n = ck_moves(&g.b, l, CK_MAX_MOVES);
    note(ATTR(LRED, BLACK), r == -1 ? "Two ways there: type every square." : n && l[0].n_caps ? "You have to jump! See the corners." : "That isn't a legal move here.");
    return 0;
}
static void hovered(void)
{
    int at = board_at(g_mouse_x, g_mouse_y);
    if (at == s_cur || (at < 0 && s_cur < 0)) return;
    s_cur = at; draw();
}

/* ------------------------------------------------------------------ */
/*  The other player                                                   */
/* ------------------------------------------------------------------ */
static int s_think_hint;
static int thinking(void)
{
    static uint64_t last;
    static int dots;
    int k = ui_poll();
    if (!term_online()) return 1;
    if (k == ' ' && !s_think_hint) return 1;
    if (k != KEY_NONE && k != KEY_CLICK) s_queued = k >= 'a' && k <= 'z' ? k - 32 : k;
    if (term_now() - last > 400) {
        last = term_now(); dots = (dots + 1) % 4;
        scr_printf(board_side_x(), 20, ATTR(LCYAN, BLACK), "Thinking%.*s   ", dots, "..."); scr_flush();
    }
    return 0;
}
static void computer(void)
{
    static const int MS[BRAIN_LEVELS] = { 400, 500, 800, 1500, 3000, 5000 };
    uint64_t start = term_now();
    BrainNote n;
    CkMove m;
    s_think_hint = 0;
    draw();
    if (!brain_move(&g.b, s_info.level, (unsigned)time(NULL) * 2654435761u ^ (unsigned)start, MS[s_info.level], thinking, &m, &n) || !term_online()) return;
    while (term_online() && term_now() - start < 600) { int k = ui_poll(); if (k != KEY_NONE && k != KEY_CLICK) s_queued = k; term_sleep(30); }
    make(&m);
    if (ck_must_capture(&g.b)) note(ATTR(YELLOW, BLACK), "Your move, and you have a jump!");
    else note(ATTR(GRAY, BLACK), g.n < 4 && !g_mouse_x ? "Your move. You can type it too: c3d4" : "Your move.");
}
static void hint(void)
{
    BrainNote n;
    CkMove m;
    char b[60], t[8];
    s_think_hint = 1; note(ATTR(LCYAN, BLACK), "Let me look..."); draw();
    if (!brain_move(&g.b, BRAIN_EXPERT, 7, 2000, thinking, &m, &n)) return;
    game_short(&m, t);
    s_hint_a = m.from; s_hint_b = m.path[m.n_path - 1]; let_go();
    snprintf(b, sizeof b, n.score > BRAIN_WIN - 200 ? "Try %s: it wins!" : "Try %s.", t);
    note(ATTR(LCYAN, BLACK), b); snd_sfx(SFX_HINT);
}
static void take_back(void)
{
    int n = s_info.mode == MODE_TWO ? 1 : g.b.turn == s_info.me ? 2 : 1;
    if (g.n < n) { note(ATTR(GRAY, BLACK), "There is nothing to take back."); snd_sfx(SFX_BAD); return; }
    game_back(&g, n);
    last_marks(); s_typed[0] = 0; keep();
    note(ATTR(GRAY, BLACK), "Taken back."); snd_sfx(SFX_MOVE);
}
static int draw_offered(void)                               /* does the computer take it? */
{
    BrainNote n;
    CkMove m;
    s_think_hint = 1;
    if (!brain_move(&g.b, BRAIN_HARD, 7, 1000, thinking, &m, &n)) return 0;
    return n.score > 60 || (g.n > 80 && n.score > -30);     /* n: from the player's side */
}

/* ------------------------------------------------------------------ */
/*  The end                                                            */
/* ------------------------------------------------------------------ */
enum { END_LEFT, END_BOARD, END_RESIGNED, END_AGREED };
static int finished(int how)                                /* 1: another one like it */
{
    CkResult why = game_result(&g);
    int draw_ = how == END_AGREED || (how == END_BOARD && why >= CK_DRAW_40), won, k, men, kings, n = 0;
    char loser = g.b.turn, b[120], t[80];
    long pts = 0, total = 0;
    s_hint_a = s_hint_b = s_cur = -1; let_go(); s_typed[0] = 0;
    won = !draw_ && loser != s_info.me;
    if (!save_end(s_player)) { elsewhere(); return 0; }
    if (s_info.mode == MODE_COMPUTER && !s_info.practice) {
        PointsRow *r = malloc(sizeof *r * 1024);
        int i;
        points_vs_computer(s_player, s_info.level, draw_ ? OUTCOME_DRAW : won ? OUTCOME_WIN : OUTCOME_LOSS);
        hub_spawn_sync();
        pts = draw_ ? play_worth(s_info.level, 1) : won ? play_worth(s_info.level, 0) : 0;
        if (r) { n = points_load(r, 1024); for (i = 0; i < n; i++) if (!strcmp(r[i].name, s_player)) total = r[i].total; free(r); }
    }
    ck_count(&g.b, loser, &men, &kings); n = men + kings;
    if (draw_) snprintf(b, sizeof b, "A draw%s%s.", how == END_AGREED ? ", agreed" : ": ", how == END_AGREED ? "" : game_words(why));
    else if (s_info.mode == MODE_TWO) snprintf(b, sizeof b, how == END_RESIGNED ? "Resigned! %s wins." : n ? "No move left! %s wins." : "The board is clear! %s wins.", loser == CK_RED ? "Black" : "Red");
    else snprintf(b, sizeof b, "%s", how == END_RESIGNED ? "You resigned." : won ? n ? "They can't move. You win!" : "You took them all! You win!" : n ? "You can't move. The computer wins." : "The computer took them all.");
    if (how == END_BOARD) {                                 /* a look at the last position first */
        note(draw_ ? ATTR(YELLOW, BLACK) : won || s_info.mode == MODE_TWO ? ATTR(LGREEN, BLACK) : ATTR(LRED, BLACK), b); draw();
    }
    snd_music(MUS_NONE); snd_sfx(draw_ ? SFX_DRAW : won || s_info.mode == MODE_TWO ? SFX_WIN : SFX_LOSE);
    if (how == END_BOARD) {
        hot_clear(); ui_footer("~Enter goes on   ~View other side"); scr_flush();
        while ((k = ui_key(IDLE_MS)) == 'V' || (k == KEY_CLICK && board_at(g_mouse_x, g_mouse_y) >= 0)) if (k == 'V') { s_flip = !s_flip; ui_forget(); board_open(s_flip); ui_footer("~Enter goes on   ~View other side"); draw(); }
        if (k == KEY_NONE) return 0;
    }
    ui_forget(); st_still(PIC_END, 13);
    scr_center(15, b, draw_ ? ATTR(YELLOW, BLACK) : won || s_info.mode == MODE_TWO ? ATTR(LGREEN, BLACK) : ATTR(LRED, BLACK));
    snprintf(t, sizeof t, "%d move%s", (g.n + 1) / 2, g.n > 2 ? "s" : ""); scr_center(17, t, ATTR(GRAY, BLACK));
    if (s_info.mode == MODE_COMPUTER) {
        if (s_info.practice) snprintf(t, sizeof t, "A practice game: no points.");
        else if (pts) snprintf(t, sizeof t, "+%ld points: %ld in your career", pts, total);
        else snprintf(t, sizeof t, "No points this time. You have %ld in your career.", total);
        scr_center(19, t, ATTR(pts ? YELLOW : GRAY, BLACK));
        if (won && s_info.level < BRAIN_MASTER) { snprintf(t, sizeof t, "Ready for %s?", LEVEL_NAME[s_info.level + 1]); scr_center(21, t, ATTR(LCYAN, BLACK)); }
    }
    ui_footer("~Again   ~Q main menu"); scr_flush();
    do k = ui_key(IDLE_MS); while (k != KEY_NONE && k != 'A' && k != 'Q' && k != KEY_ESC && k != KEY_ENTER);
    return k == 'A';
}

/* ------------------------------------------------------------------ */
/*  Playing                                                            */
/* ------------------------------------------------------------------ */
void play_help(void)
{
    static const char *const H[] = {
        "Men move one square forward, on the slant, on the dark squares.",
        "Jump over a checker of the other side to take it. If you can jump you",
        "have to, and the same checker keeps jumping while it can.",
        "Reach the far row and your man is crowned: kings move both ways.",
        "Take them all, or leave the other side without a move, and you win.",
        "",
        "With the mouse: click a checker, then a dot.",
        "With the keyboard: arrows to a checker, Enter, arrows to a dot, Enter.",
        "Or type the move: c3d4, or c3e5 to jump. c3e5g7 when there are two ways.",
        "",
        "A draw: the same position three times, or 40 moves each without a jump",
        "or a man moved.",
        "? gives a hint and T takes a move back, in practice games." };
    int i;
    ui_page(" HOW TO PLAY ");
    for (i = 0; i < (int)(sizeof H / sizeof H[0]); i++) scr_put(5, 4 + i, H[i], ATTR(GRAY, BLACK));
    scr_put(5, 18, "Every move is saved: leave any time, or lose the line, and come back.", ATTR(LCYAN, BLACK));
    ui_footer("Any key or a click goes back"); hot_area(1, 1, 80, 24, KEY_ESC); scr_flush();
    ui_key(IDLE_MS);
}
/* it's the other one's move and has been for two weeks */
static int away(void) { return s_info.mode == MODE_MATCH && g.b.turn != s_info.me && (long long)time(NULL) - s_match.since > MATCH_AWAY_DAYS * 86400LL; }
/* Esc or M: 0 = back to the game, else END_* + 1 */
static int menu(void)
{
    enum { M_BACK, M_VIEW, M_DRAW, M_RESIGN, M_HELP, M_LEAVE, M_COUNT };
    static const char *const T[M_COUNT] = { "Back to the game", "View other side", "Offer a draw", "Resign", "How to play", "Leave: it's saved" };
    static const char KEYS[] = "BVORHL";
    int sel = 0, i, k, x = board_side_x(), w = board_side_w();
    let_go(); s_typed[0] = 0; note(ATTR(GRAY, BLACK), ""); snd_sfx(SFX_SELECT); s_cur = -1; g_ui_hover = NULL; g_ui_tick = NULL;
    draw();
    for (;;) {
        hot_clear();
        scr_fill(x, 6, w, 11, ' ', ATTR(GRAY, BLACK));
        for (i = 0; i < M_COUNT; i++) { char b[40]; int n; n = snprintf(b, sizeof b, " %-*s", w - 1, i == M_DRAW && away() ? "Our win: they left" : T[i]); ui_word(x, 7 + i, b, n > w ? w : n, 2, i == sel); hot_area(x, 7 + i, w, 1, KEYS[i]); }
        ui_footer("~Up/~Down   ~Enter   ~Esc back to the game"); scr_flush();
        k = ui_key(IDLE_MS);
        if (k == KEY_NONE) return END_LEFT + 1;
        if (k == KEY_UP || k == KEY_DOWN) { sel = (sel + (k == KEY_UP ? M_COUNT - 1 : 1)) % M_COUNT; snd_sfx(SFX_SELECT); continue; }
        if (k == KEY_ESC) k = 'B';
        if (k == KEY_ENTER) k = KEYS[sel];
        if (!strchr(KEYS, k)) continue;
        hot_clear();
        if (k == 'V') s_flip = !s_flip;
        if (k == 'H') play_help();
        if (k == 'V' || k == 'H' || k == 'B') return 0;
        if (k == 'L') return END_LEFT + 1;
        if (k == 'R') return ask("Resign this game?", "YN") == 'Y' ? END_RESIGNED + 1 : 0;
        if (s_info.mode == MODE_MATCH) return END_AGREED + 1;
        if (s_info.mode == MODE_TWO) return ask("Do both of you agree to a draw?", "YN") == 'Y' ? END_AGREED + 1 : 0;
        if (g.n < 40) { note(ATTR(GRAY, BLACK), "Too early: ask after move 20."); return 0; }
        if (draw_offered()) return END_AGREED + 1;
        note(ATTR(LRED, BLACK), "The computer wants to play on."); return 0;
    }
}
/* The player's move: 1 and *m.  0: gone, or silent too long.  Else a key that isn't about moving. */
static int human(CkMove *m)
{
    while (term_online()) {
        int k, sq;
        g_ui_hover = hovered; g_ui_tick = s_tick;
        draw();
        k = s_queued; s_queued = 0;
        if (!k) k = ui_key_typed(IDLE_MS);
        if (k == KEY_NONE) return 0;
        if (k == KEY_CLICK) {
            sq = board_at(g_mouse_x, g_mouse_y); s_typed[0] = 0;
            if (sq >= 0 && touch(sq, m)) return 1;
            footer(); continue;
        }
        if (k == KEY_UP || k == KEY_DOWN || k == KEY_LEFT || k == KEY_RIGHT) {
            int v, c, r;
            if (s_cur < 0) {                                /* first on something useful: a checker that can move */
                CkMove l[CK_MAX_MOVES];
                if (s_pick >= 0) s_cur = s_pick; else if (ck_moves(&g.b, l, CK_MAX_MOVES)) s_cur = l[0].from;
                continue;
            }
            v = board_view(s_cur); c = v & 7; r = v >> 3;
            if (k == KEY_LEFT) c -= 2; else if (k == KEY_RIGHT) c += 2;
            else { r += k == KEY_UP ? -1 : 1; if (r < 0 || r > 7) continue; c += (r & 1) ? -1 : 1; }      /* the dark squares only: down and up zigzag */
            if (c < 0 || c > 7) continue;
            s_cur = board_view(r * 8 + c); continue;
        }
        if (k == KEY_PGUP || k == KEY_PGDN) { s_scroll += k == KEY_PGUP ? 12 : -12; continue; }      /* the moves made; side() keeps it in bounds */
        if (k == KEY_BKSP) { if (s_typed[0]) s_typed[strlen(s_typed) - 1] = 0; continue; }
        if (k == KEY_ESC && s_typed[0]) { s_typed[0] = 0; continue; }
        if (k == KEY_ESC && s_pick >= 0) { let_go(); footer(); continue; }
        if (k == KEY_ENTER || k == ' ') {
            int go = 0;
            if (s_typed[0]) go = typed(m, 1);
            else if (s_cur >= 0) go = touch(s_cur, m);
            else note(ATTR(GRAY, BLACK), "Choose a checker with the arrows.");
            if (go) return 1;
            footer(); continue;
        }
        if (k < 256 && (s_typed[0] ? isalnum(k) || k == '-' : strchr("abcdefghABCDEFGH", k) != NULL)) {
            size_t n = strlen(s_typed);
            if (n < sizeof s_typed - 1) { s_typed[n] = (char)tolower(k); s_typed[n + 1] = 0; }
            let_go();
            if (typed(m, 0)) return 1;
            footer(); continue;
        }
        k = k < 256 ? toupper(k) : k;
        if (k == 'V') { s_flip = !s_flip; s_cur = -1; open_board(); }
        else return k;
    }
    return 0;
}
/* somebody challenged this player, or made a move, while they were at something else */
static int news(void)
{
    static int had = -1;
    int o, n, more;
    if (had >= 0 && !match_changed()) return 0;
    n = match_waiting(s_player, &o); n += o; more = had >= 0 && n > had; had = n;
    return more;
}
static int table(void)                                      /* END_* */
{
    CkMove m;
    open_board();
    snd_music(MUS_THINK); snd_sfx(SFX_START);
    s_queued = 0; s_tick = news;
    while (term_online()) {
        int k;
        if (s_taken) return END_LEFT;
        if (game_result(&g) != CK_ONGOING) return END_BOARD;
        if (!my_turn()) { g_ui_hover = NULL; s_cur = -1; computer(); footer(); continue; }
        k = human(&m);
        if (k == 1) { s_scroll = 0; make(&m); note(ATTR(GRAY, BLACK), ""); footer(); }
        else if (!k || k == 'L') return END_LEFT;
        else if (k == KEY_TICK) { note(ATTR(YELLOW, BLACK), "A caller waits for you: see Matches."); snd_sfx(SFX_TURN); }
        else if (k == '?' && s_info.mode == MODE_COMPUTER) { if (s_info.practice) hint(); else { note(ATTR(GRAY, BLACK), "Hints are for practice games."); snd_sfx(SFX_BAD); } }
        else if (k == 'T') { if (s_info.practice || s_info.mode == MODE_TWO) take_back(); else { note(ATTR(GRAY, BLACK), "Taking back is for practice games."); snd_sfx(SFX_BAD); } }
        else if (k == 'M' || k == KEY_ESC) { int r = menu(); if (r) return r - 1; open_board(); }
    }
    return END_LEFT;
}
/* ------------------------------------------------------------------ */
/*  Today's Challenge                                                  */
/* ------------------------------------------------------------------ */
static int goes_on(const char *foot)                        /* 0: gone */
{
    int k;
    g_ui_hover = NULL; s_cur = -1; hot_clear(); ui_footer(foot); draw();
    do k = ui_key(IDLE_MS); while (k != KEY_NONE && k != KEY_ENTER && k != ' ' && (k != KEY_CLICK || board_at(g_mouse_x, g_mouse_y) >= 0));      /* a click on the board was meant for a jump that's already done */
    return k != KEY_NONE;
}
/* 100, 60 or 30 for the first, second or third try, and a point for each second under 50 */
static long daily_points(int tries, long seconds) { static const long P[3] = { 100, 60, 30 }; return P[tries] + (seconds < 50 ? 50 - seconds : 0); }
static int shot_load(const char *p)                         /* "position|c3-d4 e5xc3 b2xd4xb6" */
{
    char pos[CK_FEN_MAX];
    int n = (int)strcspn(p, "|");
    snprintf(pos, sizeof pos, "%.*s", n, p); s_shots = 0;
    for (p += n + (p[n] == '|'); *p && s_shots < 8; s_shots++) { n = (int)strcspn(p, " "); snprintf(s_shot[s_shots], sizeof s_shot[0], "%.*s", n, p); p += n; while (*p == ' ') p++; }
    return s_shots && game_new(&g, pos);
}
static int shot_next(CkMove *m) { return g.n < s_shots && ck_parse(&g.b, s_shot[g.n], m) == 1; }
static int right_move(const CkMove *m)                      /* another way round to the same thing counts too */
{
    CkGame a = g.b, b = g.b;
    CkMove r;
    if (!shot_next(&r)) return 0;
    ck_make(&a, m); ck_make(&b, &r);
    return ck_key(&a) == ck_key(&b);
}
static void why_not(const CkMove *m)
{
    CkGame a = g.b;
    CkMove l[CK_MAX_MOVES];
    char t[80], u[8], v[8];
    int n;
    game_short(m, u); ck_make(&a, m); n = ck_moves(&a, l, CK_MAX_MOVES);
    if (n && l[0].n_caps) { game_short(&l[0], v); snprintf(t, sizeof t, "Not %s: they jump %s.", u, v); }
    else snprintf(t, sizeof t, "%s doesn't win it.", u);
    note(ATTR(LRED, BLACK), t); snd_sfx(SFX_BAD);
}
static int one_puzzle(void)                                 /* 1: done, right or not; 0: left */
{
    uint64_t start;
    int right = 0, fresh = !s_day.seen;                     /* leaving to think it over costs the quick points */
    long pts = 0;
    char b[80];
    CkMove m;
    if (!shot_load(g_puzzle[daily_index(s_day.day)][s_day.step])) return 0;
    s_tick = NULL; s_info.me = g.b.turn; s_flip = g.b.turn == CK_BLACK; last_marks(); s_cur = -1; s_typed[0] = 0; s_queued = 0;
    note(ATTR(GRAY, BLACK), fresh ? "Quick answers score more." : "Welcome back.");
    s_day.seen = 1; if (day_keep(&s_day) < 0) return 0;
    open_board(); snd_sfx(SFX_START);
    start = term_now();
    while (!right && s_day.tries < 3) {
        int k = human(&m);
        if (!k || k == 'L' || k == 'Q' || k == KEY_ESC) return 0;
        if (k != 1) continue;
        if (!right_move(&m)) {
            let_go(); s_typed[0] = 0; s_day.tries++; if (day_keep(&s_day) < 0) return 0;      /* counted at once: hanging up doesn't undo it */
            why_not(&m); footer(); continue;
        }
        note(ATTR(LGREEN, BLACK), ""); make(&m);
        if (g.n >= s_shots) right = 1;
        else { note(ATTR(LGREEN, BLACK), "Yes!"); draw(); term_sleep(400); if (shot_next(&m)) make(&m); note(ATTR(LGREEN, BLACK), "Yes! Go on."); footer(); }
    }
    if (!term_online()) return 0;
    if (right) { pts = daily_points(s_day.tries, fresh ? (long)((term_now() - start) / 1000) : 50); s_day.solved++; snd_sfx(SFX_WIN); }
    else { note(ATTR(YELLOW, BLACK), "Here is how."); draw(); term_sleep(900); while (shot_next(&m)) { make(&m); draw(); term_sleep(600); } }
    s_day.score += pts;
    if (s_day.step == PUZZLES - 1) s_day.streak++;
    { DailyRow r = s_day; int k; r.step++; r.tries = r.seen = 0; k = day_keep(&r); if (k < 0) return 0; if (k && r.step == PUZZLES) { hub_queue(s_player, r.score, HUB_TODAY); hub_spawn_sync(); } }      /* the panel still shows this one */
    if (right) snprintf(b, sizeof b, "That's the shot! +%ld points", pts);
    else snprintf(b, sizeof b, "It began with %s.", s_shot[0]);
    note(right ? ATTR(LGREEN, BLACK) : ATTR(YELLOW, BLACK), b);
    if (!goes_on(s_day.step < PUZZLES - 1 ? "~Enter next puzzle" : "~Enter today's scores")) return 0;
    s_day.step++; s_day.tries = s_day.seen = 0;
    return 1;
}
void play_daily(void)
{
    memset(&s_info, 0, sizeof s_info); s_info.mode = MODE_DAILY;
    daily_get(s_player, daily_today(), &s_day); s_day_was = s_day; s_taken = 0;
    if (s_day.step < PUZZLES) snd_music(MUS_PUZZLE);
    while (s_day.step < PUZZLES) if (!one_puzzle()) { if (s_taken) elsewhere(); ui_forget(); snd_music(MUS_MENU); return; }
    snd_music(MUS_MENU); leaders(s_player, 2); ui_forget();
}

/* ------------------------------------------------------------------ */
/*  A match with another caller                                        */
/* ------------------------------------------------------------------ */
static const char *other(void) { return s_match.name[!s_side]; }
static int match_tick(void)
{
    char w[32] = "";
    int was = s_there, now = match_changed();
    if (s_match.net) { Match *m = malloc(sizeof *m); if (m) s_there = net_get(s_match.id, m) && m->here == 2; free(m); }
    else s_there = here_is(other(), w, sizeof w) && !strcmp(w, s_match.id);
    return now || s_there != was;
}
/* what happened since: their moves, their words */
static void catch_up(void)
{
    char said[MATCH_SAY], id[sizeof s_match.id], b[160];
    const char *p;
    int n, moved = 0;
    snprintf(said, sizeof said, "%s", s_match.say[!s_side]); snprintf(id, sizeof id, "%s", s_match.id);
    if (!match_get(id, &s_match)) { s_match.state = MATCH_DONE; s_match.winner = 2; s_match.why = 0; return; }
    for (p = s_match.moves, n = 0; *p; n++) {
        int len = (int)strcspn(p, " ");
        if (n >= g.n) {
            char u[64];
            CkMove mv;
            snprintf(u, sizeof u, "%.*s", len, p);
            if (ck_parse(&g.b, u, &mv) != 1) break;
            make(&mv); moved = 1;
        }
        p += len; while (*p == ' ') p++;
    }
    if (g.n > n) { match_game(&s_match, &g); last_marks(); }      /* ours didn't count: back to what's true */
    if (s_match.state == MATCH_DONE) return;
    if (moved && my_turn()) note(ck_must_capture(&g.b) ? ATTR(YELLOW, BLACK) : ATTR(GRAY, BLACK), ck_must_capture(&g.b) ? "Your move, and you have a jump!" : "Your move.");
    if (s_match.say[!s_side][0] && strcmp(said, s_match.say[!s_side])) { snprintf(b, sizeof b, "\"%s\"", s_match.say[!s_side]); note(ATTR(LCYAN, BLACK), b); snd_sfx(SFX_TURN); }
    footer();
}
static void say_something(void)
{
    char b[MATCH_SAY] = "";
    int n = 0, k;
    g_ui_hover = NULL; g_ui_tick = NULL; ui_footer("");
    for (;;) {
        scr_fill(1, 24, 79, 1, ' ', ATTR(WHITE, BLUE)); scr_printf(2, 24, ATTR(YELLOW, BLUE), "Say:"); scr_printf(7, 24, ATTR(WHITE, BLUE), "%s_", b); scr_flush();
        k = ui_key_typed(IDLE_MS);
        if (k == KEY_NONE || k == KEY_ESC) break;
        if (k == KEY_BKSP && n) b[--n] = 0;
        else if (k == KEY_ENTER) { if (n && match_say(s_match.id, s_side, b)) { char t[100]; snprintf(t, sizeof t, "You: %s", b); note(ATTR(GRAY, BLACK), t); } break; }
        else if (k >= 32 && k < 127 && n < MATCH_SAY - 5) { b[n++] = (char)k; b[n] = 0; }
    }
    footer();
}
/* their move: 0 = gone, else a key */
static int watch(void)
{
    while (term_online()) {
        int k;
        g_ui_hover = NULL; g_ui_tick = s_tick; s_cur = -1; draw();
        k = ui_key(IDLE_MS);
        if (k == KEY_NONE) return 0;
        if (k == 'V') { s_flip = !s_flip; open_board(); }
        else if (k != KEY_CLICK) return k;
    }
    return 0;
}
static void match_over(void)
{
    int won = s_match.winner == s_side, draw_ = s_match.winner == 2, w = s_match.why;
    char b[160], t[80];
    uint8_t c = draw_ ? ATTR(YELLOW, BLACK) : won ? ATTR(LGREEN, BLACK) : ATTR(LRED, BLACK);
    if (!w) return;                                         /* it isn't there any more */
    if (draw_) snprintf(b, sizeof b, "A draw%s%s.", w == WHY_AGREED ? ", agreed" : ": ", w == WHY_AGREED ? "" : game_words((CkResult)w));
    else if (w == WHY_RESIGNED) snprintf(b, sizeof b, won ? "%s resigned. You win!" : "You resigned. %s wins.", other());
    else if (w == WHY_AWAY) snprintf(b, sizeof b, won ? "%s stayed away. You win!" : "You were away too long. %s wins.", other());
    else snprintf(b, sizeof b, won ? "You beat %s!" : "%s wins.", other());
    note(c, b); snd_music(MUS_NONE); snd_sfx(draw_ ? SFX_DRAW : won ? SFX_WIN : SFX_LOSE);
    match_seen(s_match.id, s_side);
    if (!goes_on("~Enter goes on")) return;
    ui_forget(); st_still(PIC_END, 13);
    scr_center(15, b, c);
    snprintf(t, sizeof t, "%d move%s", (g.n + 1) / 2, g.n > 2 ? "s" : ""); scr_center(17, t, ATTR(GRAY, BLACK));
    if (!s_match.points) snprintf(t, sizeof t, g.n < MATCH_POINTS_PLIES ? "No points: it ended before move %d." : "No points: you two already had %d matches for points today.", g.n < MATCH_POINTS_PLIES ? MATCH_POINTS_PLIES / 2 : MATCH_POINTS_DAY);
    else if (won || draw_) snprintf(t, sizeof t, "+%d points", s_match.points);
    else snprintf(t, sizeof t, "%s gets %d points.", other(), s_match.points);
    scr_center(19, t, ATTR(YELLOW, BLACK));
    ui_footer("~Enter goes back"); hot_area(1, 1, 80, 24, KEY_ENTER); scr_flush();
    ui_key(IDLE_MS);
}
void play_match(const char *id)
{
    int asked = 0;
    if (!match_get(id, &s_match) || (s_side = match_mine(&s_match, s_player)) < 0 || s_match.state == MATCH_OFFERED || !match_game(&s_match, &g)) return;
    memset(&s_info, 0, sizeof s_info); s_info.mode = MODE_MATCH; s_info.me = s_side ? CK_BLACK : CK_RED;
    last_marks(); s_cur = -1; s_typed[0] = 0; s_queued = 0; s_flip = s_side; s_there = 0; s_tick = match_tick;
    net_live(1, s_match.id); match_tick();
    if (s_match.say[!s_side][0]) { char b[100]; snprintf(b, sizeof b, "\"%s\"", s_match.say[!s_side]); note(ATTR(LCYAN, BLACK), b); }
    else note(ATTR(GRAY, BLACK), my_turn() ? "Your move." : s_there ? "Their move." : "Their move. It can wait: just leave.");
    open_board(); snd_music(MUS_THINK); snd_sfx(SFX_START);
    while (term_online() && s_match.state == MATCH_ON) {
        CkMove m;
        int k, r;
        if (s_match.draw == !s_side && !asked) {
            char b[100];
            asked = 1; snprintf(b, sizeof b, "%.40s offers a draw. Take it?", other());
            k = ask(b, "YN");
            if (k == 'Y') match_end(s_match.id, 2, WHY_AGREED); else if (k == 'N') match_draw(s_match.id, -1);
            catch_up(); continue;
        }
        if (s_match.draw != !s_side) asked = 0;
        k = my_turn() ? human(&m) : watch();
        if (!k || k == 'L') break;
        if (k == 1) {
            char u[64];
            ck_move_text(&m, u, sizeof u);
            if (s_match.net) { note(ATTR(GRAY, BLACK), "Sending..."); draw(); }
            if (match_move(s_match.id, s_side, g.n, u)) { make(&m); note(ATTR(GRAY, BLACK), s_there ? "" : "Sent. You can leave: it will wait."); }
            else { note(ATTR(LRED, BLACK), s_match.net && !net_on() ? "The A-Net hub doesn't answer. Try again soon." : "It didn't go through. Try it again."); let_go(); s_typed[0] = 0; }
            catch_up();
        } else if (k == KEY_TICK) catch_up();
        else if (k == 'S') say_something();
        else if (k == 'M' || k == KEY_ESC) {
            r = menu() - 1;
            if (r == END_LEFT) break;
            if (r == END_RESIGNED) match_end(s_match.id, !s_side, WHY_RESIGNED);
            else if (r == END_AGREED && away()) match_end(s_match.id, s_side, WHY_AWAY);
            else if (r == END_AGREED && match_draw(s_match.id, s_side)) note(ATTR(GRAY, BLACK), "You offered a draw.");
            open_board(); catch_up();
        }
    }
    if (term_online() && s_match.state == MATCH_DONE) match_over();
    s_info.mode = MODE_COMPUTER; s_tick = NULL; net_live(0, "");
    ui_forget(); snd_music(MUS_MENU);
}

static void run(void)
{
    for (;;) {
        int how;
        last_marks(); s_cur = -1; s_typed[0] = 0;
        s_flip = s_info.mode == MODE_COMPUTER && s_info.me == CK_BLACK;
        note(ATTR(GRAY, BLACK), g.n ? "Welcome back." : my_turn() ? "Your move. Click, or arrows and Enter." : "");
        how = table();
        if (s_taken) { elsewhere(); break; }
        if (how == END_LEFT || !term_online()) break;
        if (!finished(how)) break;
        if (s_info.mode == MODE_COMPUTER) s_info.me = s_info.me == CK_RED ? CK_BLACK : CK_RED;      /* the other side this time */
        game_new(&g, NULL);
    }
    ui_forget(); snd_music(MUS_MENU);
}
void play_new(const GameInfo *info) { s_taken = 0; save_fresh(); s_info = *info; game_new(&g, NULL); run(); }
void play_saved(void) { s_taken = 0; if (save_take(s_player, &g, &s_info)) run(); }
