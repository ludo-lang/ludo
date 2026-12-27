/* The runner in a browser (#227): main.c's place in the web build. A tab cannot be waited
   in, so SDL's main callbacks call the run's pieces, once each time the screen is drawn
   (ADR-0057 3). */
#include "ludo_platform.h"
#include "run.h"

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

/* Every callback says CONTINUE, also once the run is over: anything else has SDL shut
   itself down, which takes the last picture off the page and cuts the sound. A run that is
   over takes no more turns. */

SDL_AppResult SDL_AppInit(void **state, int argc, char **argv) {
    *state = argc == 2 ? run_open(argv[1], 0) : NULL;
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
    (void)run_turn(state);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *state, SDL_AppResult result) {
    (void)result;
    (void)run_close(state);
}
