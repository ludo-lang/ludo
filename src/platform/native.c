/* What the host does its own way on a desktop. web.c is in its place in a browser. */
#include "platform.h"

const bool ludo_target_needs_opengl_window = false;

/* SDL's 2D API on SDL_GPU, by name: left to choose, SDL takes its older vulkan
   driver first (ADR-0061). */
bool ludo_target_open_renderer(ludo_platform *p) {
    p->renderer = SDL_CreateRenderer(p->window, "gpu");
    if (p->renderer != NULL) {
        return true;
    }
    char reason[256];
    (void)SDL_strlcpy(reason, SDL_GetError(), sizeof reason);
    p->renderer = SDL_CreateRenderer(p->window, NULL);
    if (p->renderer == NULL) {
        return false;
    }
    char what[96];
    (void)SDL_snprintf(what, sizeof what, "the gpu renderer did not start, using %s",
                       SDL_GetRendererName(p->renderer));
    ludo_platform_log(p, what, reason);
    return true;
}

bool ludo_target_storage_failure(char *why, size_t capacity) {
    (void)why;
    (void)capacity;
    return false; /* a write that fails here says so at once */
}
