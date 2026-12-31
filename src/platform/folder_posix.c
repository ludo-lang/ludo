/* Where a path leads, and how a file is replaced, on Linux and macOS. folder_windows.c is in its
   place on Windows, and web.c has the browser's answer. */
#define _XOPEN_SOURCE 700 /* realpath and fchmod, which C11 alone does not have */
#include "platform.h"

#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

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

bool ludo_target_is_taken(ludo_arena *arena, const char *path) {
    struct stat info;
    (void)arena;
    return lstat(path, &info) == 0;
}

static bool write_all(int file, const uint8_t *bytes, size_t len) {
    while (len != 0) {
        const ssize_t written = write(file, bytes, len);
        if (written <= 0) {
            return false;
        }
        bytes += written;
        len -= (size_t)written;
    }
    return true;
}

/* Replacing a file asks only for the right to write its folder, so whether the file itself may be
   written is asked first. The new one keeps the old mode, but not its owner. */
ludo_file_status ludo_target_save(ludo_arena *arena, const char *spare, const char *path,
                                  const uint8_t *bytes, size_t len) {
    struct stat old;
    const bool replaces = stat(path, &old) == 0;
    (void)arena;
    if (replaces && access(path, W_OK) != 0) {
        return LUDO_FILE_FAILED;
    }
    const int file = open(spare, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (file < 0) {
        return LUDO_FILE_FAILED;
    }
    if (replaces) {
        (void)fchmod(file, old.st_mode & 0777);
    }
    const bool written = write_all(file, bytes, len) && fsync(file) == 0;
    if (close(file) == 0 && written && rename(spare, path) == 0) {
        return LUDO_FILE_OK;
    }
    (void)unlink(spare);
    return LUDO_FILE_FAILED;
}
