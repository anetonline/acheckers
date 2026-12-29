/* ANetCHECKERS -- checkers (English draughts) rules engine.
 *
 * 8x8 board, the dark squares only (a1 is dark). Red starts on ranks
 * 1-3 and moves first, up the board; Black starts on ranks 6-8.
 * Captures are compulsory, a jump must be carried on while the same
 * piece can keep jumping, and a man that reaches the far row is crowned
 * and its move ends there. A side with no legal move loses. The game is
 * drawn when 40 moves each go by with no capture and no man moved, or
 * when the same position comes up a third time with the same side to
 * move.
 *
 * No OpenDoors dependency: the engine, the AI and their tests build and
 * run anywhere.
 */
#ifndef ANETCHECKERS_CHECKERS_H
#define ANETCHECKERS_CHECKERS_H

#include <stddef.h>
#include <stdint.h>

#define CK_RED   'r'
#define CK_BLACK 'b'

/* square contents */
#define CK_EMPTY      0
#define CK_RED_MAN    'r'
#define CK_RED_KING   'R'
#define CK_BLACK_MAN  'b'
#define CK_BLACK_KING 'B'

#define CK_MAX_MOVES   64        /* far more than any real position has */
#define CK_MAX_PATH    12        /* landing squares in one multi-jump */
#define CK_MAX_HISTORY 512
#define CK_DRAW_PLIES  80        /* 40 moves each with no capture and no man moved */
#define CK_FEN_MAX     48

typedef struct {
    signed char from;                    /* square index 0..63 (rank*8 + file) */
    signed char path[CK_MAX_PATH];       /* landing squares in order; path[n_path-1] is the end */
    signed char caps[CK_MAX_PATH];       /* captured squares, in order */
    unsigned char n_path, n_caps;
    unsigned char crowns;                /* a man is crowned by this move */
} CkMove;

typedef struct {
    char sq[64];                         /* CK_EMPTY or one of the piece codes */
    char turn;                           /* CK_RED or CK_BLACK */
    int quiet_plies;                     /* plies since the last capture or man move */
    int ply;                             /* plies played in this game */
    uint64_t rep[CK_MAX_HISTORY];        /* position keys since the last irreversible move */
    int n_rep;
} CkGame;

typedef enum { CK_ONGOING = 0, CK_RED_WINS, CK_BLACK_WINS, CK_DRAW_40, CK_DRAW_REPEAT } CkResult;

void ck_init(CkGame *g);
void ck_clear(CkGame *g);                /* empty board, Red to move */

/* Position string: 32 characters for the dark squares a1,c1,e1,g1,b2,...
 * ('.' empty, r R b B), a space, the side to move, a space, the quiet-ply
 * count. Returns 1 if parsed. */
int  ck_load(CkGame *g, const char *s);
void ck_save(const CkGame *g, char *out, size_t outsize);

int  ck_square(const char *name);        /* "c3" -> index, -1 if not a dark square on the board */
void ck_square_name(int sq, char out[3]);
static inline int ck_is_dark(int sq) { return ((sq >> 3) + (sq & 7)) % 2 == 0; }

/* All legal moves for the side to move (only captures, if any capture
 * exists). Returns the count. */
int  ck_moves(const CkGame *g, CkMove *out, int max_out);
void ck_make(CkGame *g, const CkMove *m);

/* Whether the side to move has a capture available. */
int  ck_must_capture(const CkGame *g);

CkResult ck_result(const CkGame *g);
int  ck_count(const CkGame *g, char side, int *men, int *kings);

/* "c3-d4" or "c3xe5xg7" */
void ck_move_text(const CkMove *m, char *out, size_t outsize);

/* Matches typed input against the legal moves. Accepts "c3d4", "c3-d4",
 * "c3 d4", "c3xe5", and full jump paths "c3xe5xc7"; a from-to pair is
 * enough for a multi-jump when only one path joins them.
 * Returns 1 and fills *out on a unique match; 0 if nothing matches;
 * -1 if the squares are legal but more than one jump path joins them
 * (the player has to give the whole path). */
int  ck_parse(const CkGame *g, const char *text, CkMove *out);

uint64_t ck_key(const CkGame *g);
uint64_t ck_z(int sq, char piece);      /* what ck_key() is made of: a piece on a square, or, with piece 0, Black to move */
int  ck_play(CkGame *g, const char *text);      /* the move, if it's legal */
long ck_perft(CkGame *g, int depth);    /* move-generator check (tests only) */

#endif
