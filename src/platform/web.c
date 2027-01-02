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

/* No tool runs here, so no path is asked about (ch6 8.19). */
const char ludo_target_separator = '/';
const char *const ludo_target_path_marks = "/";

ludo_file_status ludo_target_real_path(ludo_arena *arena, const char *path, char **real) {
    (void)arena;
    (void)path;
    (void)real;
    return LUDO_FILE_MISSING;
}

bool ludo_target_is_taken(ludo_arena *arena, const char *path) {
    (void)arena;
    (void)path;
    return false;
}

ludo_file_status ludo_target_save(ludo_arena *arena, const char *spare, const char *path,
                                  const uint8_t *bytes, size_t len) {
    (void)arena;
    (void)spare;
    (void)path;
    (void)bytes;
    (void)len;
    return LUDO_FILE_FAILED;
}

ludo_file_status ludo_target_delete(ludo_arena *arena, const char *path) {
    (void)arena;
    (void)path;
    return LUDO_FILE_FAILED;
}

ludo_file_status ludo_target_rename(ludo_arena *arena, const char *from, const char *to) {
    (void)arena;
    (void)from;
    (void)to;
    return LUDO_FILE_FAILED;
}

/* The time that requestAnimationFrame gives its callback, which Emscripten keeps from SDL. */
// clang-format off
EM_JS(double, picture_milliseconds, (void), {
    return document.timeline.currentTime ?? performance.now();
})
// clang-format on

uint64_t ludo_target_picture_time(void) {
    return (uint64_t)(picture_milliseconds() * SDL_NS_PER_MS);
}

/* ---- What a key prints (ch6 6.5.2.3) ---------------------------------------------- */

/* A browser tells of no layout, only what each press printed. SDL keeps that, but takes a layout it
   was not told of for one with no Latin letters, and its event has the US key of the place. So the
   two exceptions are made here, a key at a time: a digit of the number row, and a letter from
   U+0370 on, where Greek begins and Latin has ended. A key first pressed under Shift is the US key
   of its place until it was pressed without. */
SDL_Keycode ludo_target_printed(const SDL_KeyboardEvent *key) {
    const SDL_Keycode printed = SDL_GetKeyFromScancode(key->scancode, SDL_KMOD_NONE, false);
    const bool digit = key->scancode >= SDL_SCANCODE_1 && key->scancode <= SDL_SCANCODE_0;
    return digit || printed >= 0x370 ? key->key : printed;
}

/* ---- The lock (ch6 6.4.11) ------------------------------------------------------- */

/* When its window or tab loses the keyboard, the browser ends the lock. The page hears of the same
   when only the page around it takes the keyboard, as claude.ai may from a game in its frame. The
   player has gone nowhere then, and the browser keeps the lock. */
const bool ludo_target_unlocks_on_blur = false;

/* The browser's own, and not SDL's relative mode: that asks again by itself at the next click after
   the player took the pointer back, and tells of no movement until then. SDL sees which it is, and
   sends the motion of either. A refusal comes to nothing: it is no error on the page.
   A program may ask in every frame, and the browser hears the next one only once it has answered:
   Chromium lets go for a moment of a lock that is asked for twice at once. */
// clang-format off
EM_JS(void, ask_for_lock, (void), {
    if (Module["asksForLock"]) return;
    const answered = () => { Module["asksForLock"] = false; };
    Module["asksForLock"] = true;
    try {
        Promise.resolve(Module["canvas"].requestPointerLock()).then(answered, answered);
    } catch {
        answered();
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
