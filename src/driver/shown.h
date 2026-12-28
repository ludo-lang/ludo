/* What the runner says over the picture: why the last save does not play, and how the program
   came to pause. The text is copied, because what it is about may be given back sooner. */
#ifndef LUDO_DRIVER_SHOWN_H
#define LUDO_DRIVER_SHOWN_H

#include "ludo_frontend.h"
#include "ludo_platform.h"

/* More than any window has room for, which is 48 (platform/overlay.c). So what is left out here is
   left out on the screen too, and that says so. */
enum { SHOWN_LINES = 64 };

/* All zero shows nothing. */
typedef struct shown_text {
    ludo_arena arena;
    ludo_overlay_line lines[SHOWN_LINES];
    size_t count;
} shown_text;

/* What a message's places are read from. */
typedef struct shown_source {
    const ludo_session *session;
    const char *entry; /* the entry file's path: places are shown from its folder on, because the
                          terminal has the whole path */
} shown_source;

/* What stays over the picture until the next save that plays. Each may be of nothing. */
typedef struct shown_wrongs {
    shown_text refusal;  /* why the last save does not play (#244) */
    shown_text pictures; /* which images could not be read again (#252) */
    shown_text lost;     /* what the last reload could not keep of `persist` (#258) */
} shown_wrongs;

/* Good until the text is changed. */
ludo_overlay overlay_of(const shown_text *shown);

/* Each of these takes the place of what was shown before. */

void show_nothing(shown_text *shown);

/* A file, or NULL, and a message, which is NULL when there was no memory. */
void show_text(shown_text *shown, const char *entry, const char *path, const char *message);

/* Where it is and what it says. */
void show_refusal(shown_text *shown, shown_source from, const ludo_diagnostic *why);

/* The banner's text. */
void show_banner(shown_text *shown, const shown_wrongs *wrongs);

/* That the program is paused, what the banner has, and why: the whole report of a fault, or what
   the host cannot do and where. */
void show_pause(shown_text *shown, const shown_wrongs *wrongs, shown_source from,
                const ludo_diagnostic *why);

/* These add to it. */

/* What a reload could not keep, and where. */
void add_lost(shown_text *shown, shown_source from, const ludo_diagnostic *what);

/* An image whose file cannot be read, so that it is drawn as it was. */
void add_picture(shown_text *shown, const char *entry, const char *path, const char *problem);

#endif
