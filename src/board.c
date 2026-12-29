/* ANetCHECKERS -- the board on the screen.  See board.h.
 *
 * HD: image buffer 0 holds the empty board, buffer 1 the pieces and marks
 * (caps.c).  A square is mended by pasting its piece of buffer 0 back, then
 * whatever stands on it.  Else: squares of 7 x 5 half-block pixels. */
#include "board.h"
#include "caps.h"
#include "stage.h"
#include <stdio.h>
#include <string.h>
#define APC "\x1b_SyncTERM:"
#define ST  "\x1b\\"
#define TW 7
#define TH 5
#define LEFT 3                                              /* half blocks: the board's first column and row */
#define TOP 2

static int s_flip, s_hd;
static signed char s_man[64];                               /* 0: none; 1-4: HD_MEN + 1 */
static unsigned char s_mark[64], s_shown[64];               /* s_shown: it's on the screen as it is here */
static int s_moving = -1, s_mx, s_my;                       /* a man between squares (its square: s_moving), in board units or px */

int board_view(int sq) { return sq ^ (s_flip ? 7 : 56); }
#define view board_view
static int light(int i) { return !ck_is_dark(i); }

/* ---- HD ---- */
static int px(int u) { return u * g_hds->cw / 8; }
static int py(int u) { return u * g_hds->ch / 16; }
static void sprite(int id, int x, int y, int mask)
{
    const HdRect *r = &g_hds->rect[id];
    char b[220];
    if (mask) snprintf(b, sizeof b, APC "P;Paste;B=1;MBUF;SX=%d;SY=%d;SW=%d;SH=%d;MX=%d;MY=%d;DX=%d;DY=%d" ST, r->x, r->y, r->w, r->h, r->x, r->y, x, y);
    else snprintf(b, sizeof b, APC "P;Paste;B=1;SX=%d;SY=%d;SW=%d;SH=%d;DX=%d;DY=%d" ST, r->x, r->y, r->w, r->h, x, y);
    scr_pre(b);
}
static void hd_square(int i)
{
    int v = view(i), x = px(FRAME_UNITS + (v & 7) * SQ_UNITS), y = py(FRAME_UNITS + (v >> 3) * SQ_UNITS), m = s_mark[i];
    int w = px(FRAME_UNITS + ((v & 7) + 1) * SQ_UNITS) - x, h = py(FRAME_UNITS + ((v >> 3) + 1) * SQ_UNITS) - y;
    char b[160];
    snprintf(b, sizeof b, APC "P;Paste;B=0;SX=%d;SY=%d;SW=%d;SH=%d;DX=%d;DY=%d" ST, x, y, w, h, x, y); scr_pre(b);
    if (m & (MK_LAST | MK_PICK)) sprite(m & MK_PICK ? HD_PICK : HD_LAST, x, y, 0);
    if (s_man[i] && i != s_moving) sprite(HD_MEN + s_man[i] - 1, x, y, 1);
    if (m & MK_DOT) sprite(HD_DOT, x, y, 1);
    if ((m & MK_CAN) && !(m & (MK_CURSOR | MK_HINT))) sprite(HD_CAN, x, y, 1);
    if (m & MK_HINT) sprite(HD_HINT, x, y, 1);
    if (m & MK_CURSOR) sprite(HD_CURSOR, x, y, 1);
}

/* ---- half blocks ---- */
typedef struct { Color rgb; unsigned char x256, dos; } Ink;
enum { I_LIGHT, I_DARK, I_LAST, I_PICK, I_RED, I_RSHADE, I_BLACK, I_BSHADE, I_GOLD, I_DOT, I_CAN, I_CURSOR, I_HINT };
static const Ink INK[] = {
    { TC_RGB(226, 202, 148), 187, GRAY }, { TC_RGB(58, 122, 76), 65, GREEN }, { TC_RGB(134, 134, 48), 100, BROWN }, { TC_RGB(110, 190, 110), 71, CYAN },
    { TC_RGB(238, 62, 40), 196, LRED }, { TC_RGB(150, 28, 20), 88, RED }, { TC_RGB(52, 48, 56), 236, DGRAY }, { TC_RGB(16, 14, 18), 232, BLACK },
    { TC_RGB(255, 214, 90), 221, YELLOW }, { TC_RGB(255, 228, 120), 227, YELLOW }, { TC_RGB(150, 232, 170), 157, LGREEN }, { TC_RGB(255, 228, 90), 227, YELLOW }, { TC_RGB(90, 210, 255), 81, LCYAN } };
static unsigned char s_px[8 * TH][8 * TW];
static Color ink(int n) { return term_24bit() ? INK[n].rgb : term_256() ? INK[n].x256 : INK[n].dos; }
static void lo_man(int man, int x, int y)
{
    int i, j, k = (man - 1) & 1, black = man > 2;
    for (j = 0; j < TH; j++) for (i = 0; i < TW; i++) {
        char c = g_small[k][j][i];
        if (c != '.' && x + i >= 0 && x + i < 8 * TW && y + j >= 0 && y + j < 8 * TH) s_px[y + j][x + i] = (unsigned char)(c == 'o' ? I_GOLD : (black ? I_BLACK : I_RED) + (c == '+'));
    }
}
static void lo_board(void)
{
    int v, x, y;
    for (v = 0; v < 64; v++) {
        int i = view(v), m = s_mark[i], X = (v & 7) * TW, Y = (v >> 3) * TH, c = light(i) ? I_LIGHT : m & MK_PICK ? I_PICK : m & MK_LAST ? I_LAST : I_DARK;
        for (y = 0; y < TH; y++) for (x = 0; x < TW; x++) s_px[Y + y][X + x] = (unsigned char)c;
        if (s_man[i] && i != s_moving) lo_man(s_man[i], X, Y);
        if (m & MK_DOT) { s_px[Y + 2][X + 3] = I_DOT; s_px[Y + 2][X + 2] = I_DOT; s_px[Y + 2][X + 4] = I_DOT; }
        if (m & (MK_CAN | MK_HINT | MK_CURSOR)) {
            unsigned char e = m & MK_CURSOR ? I_CURSOR : m & MK_HINT ? I_HINT : I_CAN;
            for (x = 0; x < TW; x += TW - 1) for (y = 0; y < TH; y++) if (y != 2) s_px[Y + y][X + x] = e;
            s_px[Y][X + 1] = s_px[Y][X + TW - 2] = s_px[Y + TH - 1][X + 1] = s_px[Y + TH - 1][X + TW - 2] = e;
        }
    }
    if (s_moving >= 0) lo_man(s_man[s_moving], s_mx, s_my);
    for (y = 0; y < 4 * TH; y++) for (x = 0; x < 8 * TW; x++) {
        Color t = ink(s_px[y * 2][x]), b = ink(s_px[y * 2 + 1][x]);
        if (b >= 8 && b < 16 && t < 8) scr_putc2(LEFT + x, TOP + y, 0xDC, b, t);      /* 16 colors: a bright one has to be the text color */
        else scr_putc2(LEFT + x, TOP + y, 0xDF, t, b);
    }
}

/* ---- both ---- */
void board_open(int flip)
{
    int i;
    s_flip = !!flip; s_moving = -1;
    memset(s_man, 0, sizeof s_man); memset(s_mark, 0, sizeof s_mark); memset(s_shown, 0, sizeof s_shown);
    s_hd = caps_hd_on() && caps_picture_ready(PIC_BOARD + s_flip);
    if (s_hd) { memset(s_shown, 1, sizeof s_shown); st_still(PIC_BOARD + s_flip, 23); return; }
    scr_clear(ATTR(GRAY, BLACK));
    for (i = 0; i < 8; i++) {
        scr_putc(LEFT + i * TW + 3, TOP + 4 * TH, (unsigned char)(s_flip ? 'h' - i : 'a' + i), ATTR(BROWN, BLACK));
        scr_putc(1, TOP + (i * TH + 2) / 2, (unsigned char)(s_flip ? '1' + i : '8' - i), ATTR(BROWN, BLACK));
    }
}
int board_side_x(void) { return s_hd ? 48 : 61; }
int board_side_w(void) { return s_hd ? 32 : 20; }
void board_set(const char sq[64], const unsigned char marks[64])
{
    static const char T[] = "rRbB";
    int i;
    s_moving = -1;
    for (i = 0; i < 64; i++) {
        int man = sq[i] ? (int)(strchr(T, sq[i]) - T) + 1 : 0;
        if (man != s_man[i] || marks[i] != s_mark[i]) { s_man[i] = (signed char)man; s_mark[i] = marks[i]; s_shown[i] = 0; }
        if (s_hd && !s_shown[i]) { hd_square(i); s_shown[i] = 1; }
    }
    if (!s_hd) lo_board();
}
static void mend(int x, int y)                              /* HD: every square the moving man was over */
{
    int c, r;
    if (y < 0) y = 0;
    for (r = y / SQ_UNITS; r <= (y + SQ_UNITS - 1) / SQ_UNITS && r < 8; r++) for (c = x / SQ_UNITS; c <= (x + SQ_UNITS - 1) / SQ_UNITS && c < 8; c++) s_shown[view(r * 8 + c)] = 0;
}
void board_hop(int from, int to, int taken)
{
    int a = view(from), b = view(to), n = taken >= 0 ? 10 : 7, f, i, w = s_hd ? SQ_UNITS : TW, h = s_hd ? SQ_UNITS : TH;
    if (!s_man[from]) return;
    if (g_caps.cterm || g_caps.da2) {                       /* a plain ANSI caller may be on a slow line */
        s_moving = from; s_shown[from] = 0;
        for (f = 1; f <= n && term_online(); f++) {
            uint64_t next = term_now() + 32;
            int t = f * f * (3 * n - 2 * f), all = n * n * n;       /* off slowly, and in again */
            s_mx = ((a & 7) * (all - t) + (b & 7) * t) * w / all; s_my = ((a >> 3) * (all - t) + (b >> 3) * t) * h / all;
            if (taken >= 0) { s_my -= f * (n - f) * h * 2 / (n * n); if (s_my < 0) s_my = 0; }       /* over it, in an arc */
            if (taken >= 0 && f == n - 2) { s_man[taken] = 0; s_shown[taken] = 0; }
            if (s_hd) {
                for (i = 0; i < 64; i++) if (!s_shown[i]) { hd_square(i); s_shown[i] = 1; }
                sprite(HD_MEN + s_man[from] - 1, px(FRAME_UNITS + s_mx), py(FRAME_UNITS + s_my), 1);
                mend(s_mx, s_my);
            } else lo_board();
            scr_flush();
            if (term_now() < next) term_sleep((int)(next - term_now()));
        }
    }
    s_man[to] = s_man[from]; s_man[from] = 0; s_shown[from] = 0; s_shown[to] = 0; s_moving = -1;
    if (taken >= 0) { s_man[taken] = 0; s_shown[taken] = 0; }
}
int board_at(int col, int row)
{
    int x, y;
    if (s_hd) {
        x = (col - 1) * 8 + 4 - FRAME_UNITS; y = (row - 1) * 16 + 8 - FRAME_UNITS;
        if (x < 0 || y < 0 || x >= 8 * SQ_UNITS || y >= 8 * SQ_UNITS) return -1;
        return view(y / SQ_UNITS * 8 + x / SQ_UNITS);
    }
    x = col - LEFT; y = (row - TOP) * 2;
    if (x < 0 || y < 0 || x >= 8 * TW || y >= 8 * TH) return -1;
    return view(y / TH * 8 + x / TW);
}
