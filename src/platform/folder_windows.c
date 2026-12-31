/* Where a path leads, on Windows. folder_posix.c is in its place on Linux and macOS. */
#include "platform.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

const char ludo_target_separator = '\\';
/* The colon is a disk's, and a stream's behind a file's name. */
const char *const ludo_target_path_marks = "\\/:";

/* The longest path there is, with its end. */
enum { WIDE_MAX = 32768 };

static WCHAR *widened(ludo_arena *arena, const char *path) {
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    WCHAR *wide = length > 0 ? ludo_arena_alloc(arena, (size_t)length * sizeof *wide) : NULL;
    return wide != NULL && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide,
                                               length) == length
               ? wide
               : NULL;
}

static char *narrowed(ludo_arena *arena, const WCHAR *wide) {
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    char *path = length > 0 ? ludo_arena_alloc(arena, (size_t)length) : NULL;
    return path != NULL &&
                   WideCharToMultiByte(CP_UTF8, 0, wide, -1, path, length, NULL, NULL) == length
               ? path
               : NULL;
}

/* It begins with `\\?\`, after which Windows takes every name as it is written: none is a device,
   and none loses a dot at its end. The handle is of the file that every link leads to. */
static char *real_path(ludo_arena *arena, ludo_arena *passing, const char *path) {
    const WCHAR *asked = widened(passing, path);
    WCHAR *real = ludo_arena_alloc(passing, WIDE_MAX * sizeof *real);
    if (asked == NULL || real == NULL) {
        return NULL;
    }
    HANDLE file = CreateFileW(
        asked, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL); /* which opens a folder too */
    if (file == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    const DWORD length = GetFinalPathNameByHandleW(file, real, WIDE_MAX, FILE_NAME_NORMALIZED);
    (void)CloseHandle(file);
    return length != 0 && length < WIDE_MAX ? narrowed(arena, real) : NULL;
}

/* The room for the longest path is given back at once: a listing asks this for each file. */
char *ludo_target_real_path(ludo_arena *arena, const char *path) {
    ludo_arena passing = {0};
    char *real = real_path(arena, &passing, path);
    ludo_arena_destroy(&passing);
    return real;
}
