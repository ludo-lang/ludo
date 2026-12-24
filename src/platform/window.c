/* The SDL3 host's window (#150). */
#include "ludo_platform.h"

#include <SDL3/SDL.h>

bool ludo_window_open(ludo_window *window, const char *title, int width, int height) {
    window->handle = NULL;
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        return false;
    }
    window->handle = SDL_CreateWindow(title, width, height, 0);
    if (window->handle == NULL) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return false;
    }
    return true;
}

void ludo_window_close(ludo_window *window) {
    SDL_DestroyWindow(window->handle);
    window->handle = NULL;
    SDL_Quit();
}

const char *ludo_platform_video_driver(void) { return SDL_GetCurrentVideoDriver(); }

const char *ludo_platform_error(void) { return SDL_GetError(); }
