/* ANetCHECKERS -- A-Net Radio (https://radio.a-net.online) through the caller's
 * terminal.  A thread fetches the stream in 4-second pieces (radio/radio_cutter.py
 * makes them); snd.c hands them to the terminal, which plays them end to end.
 * hub/radio.txt: another address, or "off". */
#ifndef AK_RADIO_H
#define AK_RADIO_H
enum { RADIO_OFF, RADIO_MUSIC, RADIO_THEATRE, RADIO_STATIONS };
#define RADIO_MS 4000                       /* how long a piece plays */
int  radio_ok(void);                        /* the sysop hasn't turned it off */
void radio_tune(int station);               /* RADIO_OFF stops it */
char *radio_piece(char title[72]);          /* the next one, base64 (free() it), or NULL */
int  radio_waiting(void);                   /* how many are here */
int  radio_silent(void);                    /* it doesn't answer */
extern const char *const RADIO_NAME[RADIO_STATIONS];
#endif
