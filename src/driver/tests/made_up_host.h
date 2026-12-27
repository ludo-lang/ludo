/* The host that the runner's own tests play on: run.c is the one players have, and the clock,
   the button, the screen and the times of its files are made up here. One at a time. */
#ifndef LUDO_MADE_UP_HOST_H
#define LUDO_MADE_UP_HOST_H

#include "ludo_platform.h"

#define SECOND ((uint64_t)1000000000)
#define MS ((uint64_t)1000000)

struct ludo_platform {
    ludo_stub_state stub;
    uint64_t now;
    uint64_t work; /* how long each frame takes */
    uint64_t last; /* when the last turn began */
    uint64_t shortest;
    int entered;
    int shown;
    int shown_again; /* turns of a program that is paused */
    int restarted;
    bool keeps_picture; /* was asked to */
    int flushed;
    int open;
    int misused; /* calls that no runner should make */
    uint16_t held;
    uint16_t tapped; /* as the real one: down and up again, until the latch */
    bool f5;         /* held */
    bool screen_fails;
    bool close_requested;
    bool has_slots; /* else no slot opens, as with no memory */
    int slots_opened;
    char printed[512];   /* each line and a space */
    ludo_rect_desc rect; /* the last one filled */
    uint64_t asked;      /* a hash of every call the program made, and what was in it */
    char overlay[2048];  /* the last frame's, a line each; empty for none */
};

extern ludo_platform host;

/* Saves a source file as an editor does. Its time is the made-up clock's, which a file that
   was never saved here does not have, and no two saves share one. */
bool save_file(const char *path, const char *text);
/* The same, as an editor that writes another file and moves it into place. */
bool replace_file(const char *path, const char *text);
bool remove_file(const char *path);

#endif
