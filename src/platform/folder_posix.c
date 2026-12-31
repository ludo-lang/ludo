/* Where a path leads, on Linux and macOS. folder_windows.c is in its place on Windows, and web.c
   has the browser's answer. */
#define _XOPEN_SOURCE 700 /* realpath, which C11 alone does not have */
#include "platform.h"

#include <limits.h>
#include <stdlib.h>

const char ludo_target_separator = '/';
const char *const ludo_target_path_marks = "/";

char *ludo_target_real_path(ludo_arena *arena, const char *path) {
    char real[PATH_MAX];
    if (realpath(path, real) == NULL) {
        return NULL;
    }
    char *kept = ludo_arena_alloc(arena, SDL_strlen(real) + 1);
    if (kept != NULL) {
        SDL_memcpy(kept, real, SDL_strlen(real) + 1);
    }
    return kept;
}
