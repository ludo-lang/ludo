/* What the host does its own way on a desktop. web.c is in its place in a browser. */
#include "platform.h"

const bool ludo_target_needs_opengl_window = false;
const bool ludo_target_unlocks_on_blur = true;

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

uint64_t ludo_target_picture_time(void) { return SDL_GetTicksNS(); }

/* SDL knows the layout, and its defaults are ch6 6.5.2.3's two exceptions. */
SDL_Keycode ludo_target_printed(const SDL_KeyboardEvent *key) { return key->key; }

void ludo_target_follow_lock(ludo_platform *p) { (void)p; }

/* SDL keeps a request of a window without the keyboard until it has it. A program asks again. */
void ludo_target_lock(ludo_platform *p) {
    if (SDL_GetKeyboardFocus() == p->window && SDL_SetWindowRelativeMouseMode(p->window, true)) {
        ludo_input_locked(p, true);
    }
}

/* SDL puts the cursor where it counts the pointer to be, so that is first set back to where it was
   locked. Without the keyboard SDL has done it, and the cursor is another window's to move. */
void ludo_target_unlock(ludo_platform *p) {
    if (p->pointer_inside && SDL_GetKeyboardFocus() == p->window) {
        SDL_WarpMouseInWindow(p->window, p->pointer_at.x, p->pointer_at.y);
    }
    (void)SDL_SetWindowRelativeMouseMode(p->window, false);
    ludo_input_locked(p, false);
}
