/* What the host does its own way in a browser. native.c is in its place on a desktop. */
#include "platform.h"

#include <emscripten.h>
#include <emscripten/html5.h>

/* Given another kind, the browser's renderer makes the window again, and the page's size
   for it is lost. */
const bool ludo_target_needs_opengl_window = true;

/* WebGL or nothing: SDL has no other renderer that works in a browser. With vsync off,
   SDL's default, it would call the turns by a timer and not as the screen is drawn. */
bool ludo_target_open_renderer(ludo_platform *p) {
    if (!SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0)) { /* an opaque surface (ch6 4.1.5) */
        return false;
    }
    p->renderer = SDL_CreateRenderer(p->window, "opengles2");
    return p->renderer != NULL && SDL_SetRenderVSync(p->renderer, 1);
}

/* A file is only in memory here, and the browser says later, to web/files.js, whether it
   kept it. */
EM_JS_DEPS(ludo_storage, "$stringToUTF8");
// clang-format off
EM_JS(bool, browser_failure, (char *why, size_t capacity), {
    const failure = Module["storageFailure"];
    if (failure) stringToUTF8(failure, why, capacity);
    return !!failure;
})
// clang-format on

bool ludo_target_storage_failure(char *why, size_t capacity) {
    return browser_failure(why, capacity);
}

/* ---- The lock (ch6 6.4.11) ------------------------------------------------------- */

/* The browser's own, and not SDL's relative mode: that asks again by itself at the next click after
   the player took the pointer back, and tells of no movement until then. SDL sees which it is, and
   sends the motion of either. A refusal comes to nothing: it is no error on the page. */
// clang-format off
EM_JS(void, ask_for_lock, (void), {
    try {
        Promise.resolve(Module["canvas"].requestPointerLock()).catch(() => {});
    } catch {
    }
})
// clang-format on

void ludo_target_lock(ludo_platform *p) {
    (void)p;
    ask_for_lock();
}

void ludo_target_unlock(ludo_platform *p) {
    (void)p;
    (void)emscripten_exit_pointerlock();
}

/* It may be granted after the program let go of it, or stopped, and then nobody else ends it. */
static bool lock_changed(int type, const EmscriptenPointerlockChangeEvent *change, void *context) {
    const ludo_platform *p = context;
    SDL_Event event = {.type = LUDO_EVENT_LOCK};
    (void)type;
    if (change->isActive && !p->wants_lock) {
        (void)emscripten_exit_pointerlock();
    }
    event.user.code = change->isActive ? 1 : 0;
    (void)SDL_PushEvent(&event);
    return false;
}

/* SDL takes every listener of the document's away when it closes, this one too. */
void ludo_target_follow_lock(ludo_platform *p) {
    (void)emscripten_set_pointerlockchange_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, p, false,
                                                    lock_changed);
}
