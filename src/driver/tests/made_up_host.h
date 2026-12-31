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
    void (*refused)(void *context);
    void *context;
    const char *unsupported; /* this frame's, or NULL */
    int flushed;
    int freed; /* the pointer */
    int keyboard_player;
    bool takes_text;
    int open;
    int misused; /* calls that no runner should make */
    uint16_t held;
    uint16_t tapped; /* as the real one: down and up again, until the latch */
    bool f5;         /* held */
    bool screen_fails;
    bool close_requested;
    bool has_slots; /* else no slot opens, as with no memory */
    int slots_opened;
    char printed[512];    /* each line and a space */
    ludo_rect_desc rect;  /* the last one filled */
    char images[8][32];   /* what each one's file had when it was read; the first has the id 1 */
    uint32_t versions[8]; /* of each */
    int image_count;
    int images_read;        /* also those that could not be */
    char sprite[32];        /* the picture in the last one drawn */
    ludo_slice sprite_part; /* {0} for a whole one */
    ludo_vec2 sprite_position;
    uint64_t asked;          /* a hash of every call the program made, and what was in it */
    char works_in[64];       /* the folder that the runner gave, or empty */
    ludo_stub_folder folder; /* what is in it; the test's to destroy */
    char overlay[2048];      /* the last frame's, a line each; empty for none */
};

extern ludo_platform host;

/* The one folder that there is, for a tool. */
#define MADE_UP_FOLDER "made/up"

/* An image file is good when it starts so. */
#define PICTURE "PNG "

/* Saves a file as an editor does. Its time is the made-up clock's, which a file that
   was never saved here does not have, and no two saves share one. */
bool save_file(const char *path, const char *text);
/* The same, as an editor that writes another file and moves it into place. */
bool replace_file(const char *path, const char *text);
bool remove_file(const char *path);

#endif
