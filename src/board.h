/* ANetCHECKERS -- the board on the screen: pixels in HD, else half blocks.  Only
 * squares that change are sent.  Squares are checkers.h's: a1 = 0, h8 = 63. */
#ifndef AK_BOARD_H
#define AK_BOARD_H
#include "checkers.h"
enum { MK_LAST = 1, MK_PICK = 2, MK_DOT = 8, MK_CAN = 16, MK_CURSOR = 32, MK_HINT = 64 };      /* MK_CAN: it may move */
void board_open(int flip);                                 /* clears the screen; flip: Black at the bottom */
int  board_side_x(void);                                   /* where the text beside it may start, and how wide it is */
int  board_side_w(void);
void board_set(const char sq[64], const unsigned char marks[64]);        /* with the next scr_flush() */
void board_hop(int from, int to, int taken);               /* the piece there now; taken: the one it jumps, -1: none; flushes */
int  board_at(int col, int row);                           /* the square under a character cell, -1: none */
int  board_view(int sq);                                   /* where it is on the screen: 0 top left .. 63; its own inverse */
#endif
