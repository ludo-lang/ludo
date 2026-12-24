/* The SDL3 host (ADR-0057), as far as #150 takes it: a window that opens and
 * closes. Implementing interp/'s host interface is the work this makes room for.
 *
 * No SDL type is visible here, so what includes this header does not need SDL's.
 */
#ifndef LUDO_PLATFORM_H
#define LUDO_PLATFORM_H

#include <stdbool.h>

struct SDL_Window;

/* Caller-owned, and holding nothing until ludo_window_open succeeds. */
typedef struct ludo_window {
    struct SDL_Window *handle;
} ludo_window;

/* Starts SDL's video subsystem and shows a window. False on failure, with
   nothing left to close and the reason in ludo_platform_error. */
bool ludo_window_open(ludo_window *window, const char *title, int width, int height);

/* Destroys the window and shuts SDL down. */
void ludo_window_close(ludo_window *window);

/* The video driver SDL chose, such as "x11"; NULL while no window is open. */
const char *ludo_platform_video_driver(void);

/* Why the last call failed, in SDL's words. SDL owns the text. */
const char *ludo_platform_error(void);

#endif /* LUDO_PLATFORM_H */
