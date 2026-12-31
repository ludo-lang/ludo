/* Where a path leads, on Linux and macOS. folder_windows.c is in its place on Windows, and web.c
   has the browser's answer. */
#define _XOPEN_SOURCE 700 /* realpath, which C11 alone does not have */
#include "platform.h"

#include <limits.h>
#include <stdlib.h>

const char ludo_target_separator = '/';
const char *const ludo_target_path_marks = "/";

ludo_file_status ludo_target_real_path(ludo_arena *arena, const char *path, char **real) {
    char found[PATH_MAX];
    if (realpath(path, found) == NULL) {
        return LUDO_FILE_MISSING;
    }
    *real = ludo_arena_alloc(arena, SDL_strlen(found) + 1);
    if (*real == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    SDL_memcpy(*real, found, SDL_strlen(found) + 1);
    return LUDO_FILE_OK;
}
