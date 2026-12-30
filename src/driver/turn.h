/* The two things a turn of the loop owes that need no window: the edges of
   buttons, keys and pointer buttons, and the 60 Hz. No clock and no input device is read here. */
#ifndef LUDO_DRIVER_TURN_H
#define LUDO_DRIVER_TURN_H

#include "ludo_interp.h"

typedef struct levels {
    uint16_t buttons[LUDO_PLAYER_COUNT];
    uint16_t pads[LUDO_PLAYER_COUNT];
    bool keys[LUDO_KEY_COUNT];
    uint8_t pointer;
} levels;

/* ch6 6.4.2: sets pressed and released from the levels of this latch and the one
   before, and keeps this one's in down for the next. down starts at zero. The latch before counts
   as if the keyboard had been whose it is now (ch6 6.4.7.3). */
void find_edges(levels *down, ludo_frame_input *input);

/* ch5 10.1's step is 1/60 s, which is no whole number of nanoseconds, so turns are
   counted from a start and the error never adds up. All zero is a pace whose first
   turn is due at once. */
typedef struct pace {
    uint64_t start;  /* nanoseconds */
    uint64_t turns;  /* begun since start */
    uint64_t steady; /* when the last turn's call was due by the rhythm of the calls */
    uint64_t late;   /* how long after that start is: a call that was late began it */
} pace;

/* Whether a turn begins now; if so it is counted. A call before the turn is due is
   false, but for the little that a screen's jitter makes it early. A turn that is late
   by less than a step leaves the ones after it where they were, so one slow frame
   leaves the rate alone. One that is off by very little moves them a little, so that they
   stay with a screen whose rate is nearly a multiple of 60 Hz. Later than that, the time is lost
   and the simulation slows down (ch5 10.4): it is never made up in a burst. A screen slower than 60
   Hz gets there a little at a time, and may do so on a call that was late itself: the call after
   it, on time for the screen, is then not too early. */
bool begin_turn(pace *p, uint64_t now);

/* When the next turn is due: in the past if there is no wait. */
uint64_t next_turn(const pace *p);

#endif
