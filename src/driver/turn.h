/* The two things a turn of the loop owes that need no window: the edges of
   buttons and keys, and the 60 Hz. No clock and no input device is read here. */
#ifndef LUDO_DRIVER_TURN_H
#define LUDO_DRIVER_TURN_H

#include "ludo_interp.h"

typedef struct levels {
    uint16_t buttons[LUDO_PLAYER_COUNT];
    bool keys[LUDO_KEY_COUNT];
} levels;

/* ch6 6.4.2: sets pressed and released from the levels of this latch and the one
   before, and keeps this one's in down for the next. down starts at zero. */
void find_edges(levels *down, ludo_frame_input *input);

/* ch5 10.1's step is 1/60 s, which is no whole number of nanoseconds, so turns are
   counted from a start and the error never adds up. */
typedef struct pace {
    uint64_t start; /* nanoseconds */
    uint64_t turns; /* since start */
} pace;

/* When the turn after the one that ends now may begin; at or before now if there is
   no wait. A turn that ends late by less than a step shortens the next wait, so one
   slow frame leaves the rate alone. Later than that, the time is lost and the
   simulation slows down (ch5 10.4): it is never made up in a burst. */
uint64_t next_turn(pace *p, uint64_t now);

#endif
