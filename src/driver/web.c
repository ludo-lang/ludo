/* The runner in a browser (#227): main.c's place in the web build. A tab cannot be waited
   in, so SDL's main callbacks call the run's pieces, once each time the screen is drawn
   (ADR-0057 3). */
#include "ludo_platform.h"
#include "run.h"

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <emscripten.h>

/* The page's, and it throws. The exception goes out through every caller of the program,
   so none of them returns (ch5 6.3.3), and the browser asks for no more turns. */
// clang-format off
EM_JS(void, throw_stopped, (void), { Module.stopped(); })
// clang-format on

/* For a run that something stopped, once that is reported. Nothing is closed: the last
   picture stays, and the sound that is queued plays out. */
static void leave_if_stopped(const runner *r) {
    if (run_status(r) != 0) {
        throw_stopped();
    }
}

/* Every callback says CONTINUE, also once the run is over: anything else has SDL shut
   itself down, which takes the last picture off the page and cuts the sound. A run that is
   over takes no more turns. */

SDL_AppResult SDL_AppInit(void **state, int argc, char **argv) {
    *state = argc == 2 ? run_open(argv[1], NULL, 0, RUN_FILES_BY_NAME, &interpreter) : NULL;
    leave_if_stopped(*state);
    return SDL_APP_CONTINUE;
}

/* SDL empties its queue into here before each turn, so begin_frame would find it empty. */
SDL_AppResult SDL_AppEvent(void *state, SDL_Event *event) {
    ludo_platform *platform = run_platform(state);
    if (platform != NULL) {
        ludo_platform_event(platform, event);
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *state) {
    if (!run_turn(state)) {
        leave_if_stopped(state);
    }
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *state, SDL_AppResult result) {
    (void)result;
    (void)run_close(state);
}
