/* Where a path leads, and how a file is replaced, deleted and renamed, on Windows. folder_posix.c
 * is in its place on Linux and macOS. */
#include "platform.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

const char ludo_target_separator = '\\';
/* The colon is a disk's, and a stream's behind a file's name. */
const char *const ludo_target_path_marks = "\\/:";

/* The longest path there is, with its end. */
enum { WIDE_MAX = 32768 };

/* Bytes that are no UTF-8 name nothing here. */
static ludo_file_status widened(ludo_arena *arena, const char *path, WCHAR **wide) {
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (length <= 0) {
        return LUDO_FILE_MISSING;
    }
    *wide = ludo_arena_alloc(arena, (size_t)length * sizeof **wide);
    if (*wide == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, *wide, length) == length
               ? LUDO_FILE_OK
               : LUDO_FILE_MISSING;
}

static ludo_file_status narrowed(ludo_arena *arena, const WCHAR *wide, char **path) {
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (length <= 0) {
        return LUDO_FILE_MISSING;
    }
    *path = ludo_arena_alloc(arena, (size_t)length);
    if (*path == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    return WideCharToMultiByte(CP_UTF8, 0, wide, -1, *path, length, NULL, NULL) == length
               ? LUDO_FILE_OK
               : LUDO_FILE_MISSING;
}

/* It begins with `\\?\`, after which Windows takes every name as it is written: none is a device,
   and none loses a dot at its end. The handle is of the file that every link leads to. */
static ludo_file_status real_path(ludo_arena *arena, ludo_arena *passing, const char *path,
                                  char **real) {
    WCHAR *asked = NULL;
    WCHAR *found = ludo_arena_alloc(passing, WIDE_MAX * sizeof *found);
    const ludo_file_status status = widened(passing, path, &asked);
    if (status != LUDO_FILE_OK || found == NULL) {
        return found == NULL ? LUDO_FILE_NO_MEMORY : status;
    }
    HANDLE file = CreateFileW(
        asked, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL); /* which opens a folder too */
    if (file == INVALID_HANDLE_VALUE) {
        return LUDO_FILE_MISSING;
    }
    const DWORD length = GetFinalPathNameByHandleW(file, found, WIDE_MAX, FILE_NAME_NORMALIZED);
    (void)CloseHandle(file);
    return length != 0 && length < WIDE_MAX ? narrowed(arena, found, real) : LUDO_FILE_MISSING;
}

/* The room for the longest path is given back at once: a listing asks this for each file. */
ludo_file_status ludo_target_real_path(ludo_arena *arena, const char *path, char **real) {
    ludo_arena passing = {0};
    const ludo_file_status status = real_path(arena, &passing, path, real);
    ludo_arena_destroy(&passing);
    return status;
}

bool ludo_target_is_taken(ludo_arena *arena, const char *path) {
    WCHAR *wide = NULL;
    return widened(arena, path, &wide) != LUDO_FILE_OK ||
           GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES;
}

static bool write_all(HANDLE file, const uint8_t *bytes, size_t len) {
    enum { MOST = 1 << 30 };
    while (len != 0) {
        const DWORD part = len < MOST ? (DWORD)len : MOST;
        DWORD written = 0;
        if (!WriteFile(file, bytes, part, &written, NULL) || written == 0) {
            return false;
        }
        bytes += written;
        len -= written;
    }
    return true;
}

/* Whether the file may be written, or is not there. To replace one, Windows asks only for the right
   to delete it. */
static bool may_write(const WCHAR *path) {
    HANDLE file =
        CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES;
    }
    return CloseHandle(file);
}

/* Fails for a file that another program has open and does not let anyone delete. The new file has
   the rights that its folder gives, and not those that the old one had of its own. */
ludo_file_status ludo_target_save(ludo_arena *arena, const char *spare, const char *path,
                                  const uint8_t *bytes, size_t len) {
    WCHAR *from = NULL;
    WCHAR *to = NULL;
    if (widened(arena, spare, &from) != LUDO_FILE_OK || widened(arena, path, &to) != LUDO_FILE_OK) {
        return LUDO_FILE_NO_MEMORY; /* the paths were widened before */
    }
    if (!may_write(to)) {
        return LUDO_FILE_FAILED;
    }
    HANDLE file =
        CreateFileW(from, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return LUDO_FILE_FAILED;
    }
    const bool written = write_all(file, bytes, len) && FlushFileBuffers(file);
    if (CloseHandle(file) && written && MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING)) {
        return LUDO_FILE_OK;
    }
    (void)DeleteFileW(from);
    return LUDO_FILE_FAILED;
}

ludo_file_status ludo_target_delete(ludo_arena *arena, const char *path) {
    WCHAR *wide = NULL;
    const ludo_file_status status = widened(arena, path, &wide);
    if (status != LUDO_FILE_OK) {
        return status;
    }
    return may_write(wide) && DeleteFileW(wide) ? LUDO_FILE_OK : LUDO_FILE_FAILED;
}

/* Without MOVEFILE_REPLACE_EXISTING, Windows itself refuses a path that something has, and takes
   the file's own in another case. */
ludo_file_status ludo_target_rename(ludo_arena *arena, const char *from, const char *to) {
    WCHAR *old = NULL;
    WCHAR *new = NULL;
    ludo_file_status status = widened(arena, from, &old);
    if (status == LUDO_FILE_OK) {
        status = widened(arena, to, &new);
    }
    if (status != LUDO_FILE_OK) {
        return status;
    }
    return MoveFileExW(old, new, 0) ? LUDO_FILE_OK : LUDO_FILE_FAILED;
}
