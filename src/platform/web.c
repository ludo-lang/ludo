/* What the host does its own way in a browser. native.c is in its place on a desktop. */
#include "platform.h"

#include <emscripten.h>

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
