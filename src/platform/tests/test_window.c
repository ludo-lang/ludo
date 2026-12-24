/* A window opens on a real display server and closes again (#150). SDL's dummy
   and offscreen drivers would also "open" one, so the driver is asserted. */
#include "ludo_platform.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <string.h>

/* Long enough for a slow CI runner's X server; a local one answers at once. */
enum { EVENT_TIMEOUT_MS = 10000 };

/* The server asks for a window's contents only once it has mapped it, so an
   expose event is the server's word that the window is up, not SDL's. */
static bool wait_until_exposed(void) {
    Uint64 deadline = SDL_GetTicks() + EVENT_TIMEOUT_MS;
    while (SDL_GetTicks() < deadline) {
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, 100) && event.type == SDL_EVENT_WINDOW_EXPOSED) {
            return true;
        }
    }
    return false;
}

static void window_opens_and_closes(void) {
    ludo_window window;
    bool opened = ludo_window_open(&window, "ludo", 320, 180);
    LUDO_CHECK(opened);
    if (!opened) {
        (void)fprintf(stderr, "SDL: %s\n", ludo_platform_error());
        return;
    }
    const char *driver = ludo_platform_video_driver();
    LUDO_CHECK(driver != NULL && strcmp(driver, "x11") == 0);
    (void)printf("video driver: %s\n", driver != NULL ? driver : "none");
    LUDO_CHECK(wait_until_exposed());

    ludo_window_close(&window);
    LUDO_CHECK(window.handle == NULL);
    LUDO_CHECK(ludo_platform_video_driver() == NULL);
}

static void a_window_opens_again_after_closing(void) {
    ludo_window window;
    bool opened = ludo_window_open(&window, "ludo", 320, 180);
    LUDO_CHECK(opened);
    if (opened) {
        ludo_window_close(&window);
    }
}

static void a_failed_open_leaves_nothing_open(void) {
    ludo_window window;
    LUDO_CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "none", SDL_HINT_OVERRIDE));
    LUDO_CHECK(!ludo_window_open(&window, "ludo", 320, 180));
    LUDO_CHECK(window.handle == NULL);
    LUDO_CHECK(ludo_platform_error()[0] != '\0');
    LUDO_CHECK(ludo_platform_video_driver() == NULL);
}

LUDO_TEST_MAIN({
    window_opens_and_closes();
    a_window_opens_again_after_closing();
    a_failed_open_leaves_nothing_open();
})
