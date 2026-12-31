/* A tool's folder (ch6 8.19 to 8.24): what is in it, and what its files hold. The disk is asked at
   each call, because another program may work in the same folder. */
#include "platform.h"

enum { LUDO_FOLDER = 1 };

/* ---- Paths ------------------------------------------------------------------------- */

/* directory/name, with this system's separator. */
static char *joined(ludo_arena *arena, const char *directory, const char *name, size_t length) {
    const size_t before = SDL_strlen(directory);
    char *path = ludo_arena_alloc(arena, before + length + 2);
    if (path == NULL) {
        return NULL;
    }
    SDL_memcpy(path, directory, before);
    path[before] = ludo_target_separator;
    for (size_t i = 0; i < length; i++) {
        path[before + 1 + i] = name[i] == '/' ? ludo_target_separator : name[i];
    }
    path[before + 1 + length] = '\0';
    return path;
}

/* Whether a real path is the root's, or in it. */
static bool is_under(const char *root, const char *real) {
    const size_t length = SDL_strlen(root);
    return SDL_strncmp(root, real, length) == 0 &&
           (real[length] == '\0' || real[length] == ludo_target_separator);
}

/* A name that is a path to the system: the host interface knows of `/` alone (ch6 8.21). */
static bool leads_elsewhere(const uint8_t *path, size_t length) {
    for (size_t i = 0; i < length; i++) {
        if (path[i] != '/' && SDL_strchr(ludo_target_path_marks, path[i]) != NULL) {
            return true;
        }
    }
    return false;
}

/* ---- Listing (ch6 8.22) -------------------------------------------------------------- */

typedef struct names {
    char **items;
    size_t count;
    size_t capacity;
} names;

typedef struct walk {
    ludo_arena *keeps; /* the listing's */
    ludo_arena passing;
    size_t root; /* the length of its path */
    names files;
    names folders;  /* still to be walked */
    const char *at; /* the one that is walked now */
    ludo_file_status status;
} walk;

static void add_name(walk *w, names *to, ludo_arena *arena, char *name) {
    char **items = ludo_arena_grow(arena, to->items, to->count, &to->capacity, sizeof *items);
    if (items == NULL || name == NULL) {
        w->status = LUDO_FILE_NO_MEMORY;
        return;
    }
    to->items = items;
    items[to->count++] = name;
}

/* The path from the root, as a program has it. */
static char *relative(const walk *w, const char *path) {
    char *name = ludo_arena_alloc(w->keeps, SDL_strlen(path) - w->root);
    if (name == NULL) {
        return NULL;
    }
    size_t length = 0;
    for (const char *it = path + w->root + 1; *it != '\0'; it++) {
        name[length++] = *it == ludo_target_separator ? '/' : *it;
    }
    name[length] = '\0';
    return name;
}

/* A link is left out: what it leads to is outside, or in the listing by its own name, or a folder
   that it is in itself. So is what has gone since its folder was asked. */
static SDL_EnumerationResult SDLCALL visit(void *context, const char *directory, const char *name) {
    walk *w = context;
    (void)directory;
    if (name[0] == '.') {
        return SDL_ENUM_CONTINUE;
    }
    char *path = joined(&w->passing, w->at, name, SDL_strlen(name));
    if (path == NULL) {
        w->status = LUDO_FILE_NO_MEMORY;
        return SDL_ENUM_FAILURE;
    }
    char *real = NULL;
    const ludo_file_status found = ludo_target_real_path(&w->passing, path, &real);
    if (found == LUDO_FILE_NO_MEMORY) {
        w->status = found;
        return SDL_ENUM_FAILURE;
    }
    SDL_PathInfo info;
    if (found != LUDO_FILE_OK || SDL_strcmp(real, path) != 0 || !SDL_GetPathInfo(path, &info)) {
        return SDL_ENUM_CONTINUE;
    }
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        add_name(w, &w->folders, &w->passing, path);
    } else if (info.type == SDL_PATHTYPE_FILE) {
        add_name(w, &w->files, w->keeps, relative(w, path));
    }
    return w->status == LUDO_FILE_OK ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
}

static void walk_folder(walk *w, char *path) {
    const char *open = joined(&w->passing, path, "", 0); /* the root of a disk needs the end */
    w->at = path;
    if (open == NULL) {
        w->status = LUDO_FILE_NO_MEMORY;
    } else if (!SDL_EnumerateDirectory(open, visit, w) && w->status == LUDO_FILE_OK) {
        const bool is_there = SDL_GetPathInfo(open, NULL);
        w->status = is_there                      ? LUDO_FILE_FAILED
                    : SDL_strlen(path) == w->root ? LUDO_FILE_MISSING
                                                  : LUDO_FILE_OK;
    }
}

static int SDLCALL by_bytes(const void *a, const void *b) {
    return SDL_strcmp(*(char *const *)a, *(char *const *)b);
}

static ludo_file_status host_list_files(void *context, ludo_folder_id id, size_t *count) {
    platform_folder *folder = &((ludo_platform *)context)->folder;
    (void)id;
    ludo_arena listing = {0};
    walk w = {.keeps = &listing, .root = SDL_strlen(folder->root)};
    add_name(&w, &w.folders, &w.passing, folder->root);
    while (w.status == LUDO_FILE_OK && w.folders.count != 0) {
        walk_folder(&w, w.folders.items[--w.folders.count]);
    }
    ludo_arena_destroy(&w.passing);
    if (w.status != LUDO_FILE_OK) {
        ludo_arena_destroy(&listing);
        return w.status;
    }
    if (w.files.count != 0) {
        SDL_qsort(w.files.items, w.files.count, sizeof *w.files.items, by_bytes);
    }
    ludo_arena_destroy(&folder->listing);
    folder->listing = listing;
    folder->listed = w.files.items;
    folder->listed_count = w.files.count;
    *count = w.files.count;
    return LUDO_FILE_OK;
}

static size_t host_listed_file(void *context, ludo_folder_id id, size_t index, const uint8_t **path,
                               size_t *len) {
    const platform_folder *folder = &((const ludo_platform *)context)->folder;
    (void)id;
    if (index < folder->listed_count) {
        *path = (const uint8_t *)folder->listed[index];
        *len = SDL_strlen(folder->listed[index]);
    }
    return folder->listed_count;
}

/* ---- Reading (ch6 8.23) -------------------------------------------------------------- */

/* The bytes are in folder->read until the next one. */
static ludo_file_status load(platform_folder *folder, const char *path, const uint8_t **bytes,
                             size_t *len) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) {
        return LUDO_FILE_MISSING;
    }
    uint8_t *room =
        info.size < SIZE_MAX ? ludo_arena_alloc(&folder->read, (size_t)info.size + 1) : NULL;
    if (room == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    SDL_IOStream *file = SDL_IOFromFile(path, "rb");
    if (file == NULL) {
        return LUDO_FILE_FAILED;
    }
    *len = SDL_ReadIO(file, room, (size_t)info.size);
    *bytes = room;
    const bool failed = *len < info.size && SDL_GetIOStatus(file) == SDL_IO_STATUS_ERROR;
    (void)SDL_CloseIO(file);
    return failed ? LUDO_FILE_FAILED : LUDO_FILE_OK;
}

/* What nothing at this path is: the nearest folder above it that is there says whether a link had
   led out by then, so a tool learns nothing of what is outside. Cuts the path. */
static ludo_file_status missing_or_outside(platform_folder *folder, char *path) {
    ludo_file_status found = LUDO_FILE_MISSING;
    char *real = NULL;
    while (found == LUDO_FILE_MISSING && SDL_strlen(path) > SDL_strlen(folder->root)) {
        *SDL_strrchr(path, ludo_target_separator) = '\0';
        if (path[0] == '\0') {
            break; /* the root of a disk, which all is in */
        }
        found = ludo_target_real_path(&folder->read, path, &real);
    }
    if (found == LUDO_FILE_OK && !is_under(folder->root, real)) {
        return LUDO_FILE_OUTSIDE;
    }
    return found == LUDO_FILE_NO_MEMORY ? found : LUDO_FILE_MISSING;
}

static ludo_file_status host_read_file(void *context, ludo_folder_id id, const uint8_t *path,
                                       size_t path_len, const uint8_t **bytes, size_t *len) {
    platform_folder *folder = &((ludo_platform *)context)->folder;
    (void)id;
    const ludo_file_status written = ludo_file_path_status(path, path_len);
    if (written != LUDO_FILE_OK) {
        return written;
    }
    if (leads_elsewhere(path, path_len)) {
        return LUDO_FILE_OUTSIDE;
    }
    ludo_arena_destroy(&folder->read);
    folder->read = (ludo_arena){0};
    char *asked = joined(&folder->read, folder->root, (const char *)path, path_len);
    if (asked == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    char *real = NULL;
    const ludo_file_status found = ludo_target_real_path(&folder->read, asked, &real);
    if (found == LUDO_FILE_MISSING) {
        return missing_or_outside(folder, asked);
    }
    if (found != LUDO_FILE_OK) {
        return found;
    }
    return is_under(folder->root, real) ? load(folder, real, bytes, len) : LUDO_FILE_OUTSIDE;
}

/* ---- Opening ------------------------------------------------------------------------- */

bool ludo_platform_is_folder(const char *path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

bool ludo_folder_open(ludo_platform *p) {
    if (p->config.folder == NULL) {
        return true;
    }
    char *root = NULL;
    if (ludo_target_real_path(&p->arena, p->config.folder, &root) != LUDO_FILE_OK) {
        return SDL_SetError("there is no folder %s", p->config.folder);
    }
    const size_t length = SDL_strlen(root);
    if (length != 0 && root[length - 1] == ludo_target_separator) { /* the root of a disk */
        root[length - 1] = '\0';
    }
    p->folder.root = root;
    return true;
}

void ludo_folder_close(ludo_platform *p) {
    ludo_folder_restart(p);
    ludo_arena_destroy(&p->folder.read);
}

void ludo_folder_restart(ludo_platform *p) {
    ludo_arena_destroy(&p->folder.listing);
    p->folder.listing = (ludo_arena){0};
    p->folder.listed = NULL;
    p->folder.listed_count = 0;
}

void ludo_folder_wire(const ludo_platform *p, ludo_host *host, ludo_host_constants *constants) {
    host->list_files = host_list_files;
    host->listed_file = host_listed_file;
    host->read_file = host_read_file;
    constants->folder = p->folder.root != NULL ? LUDO_FOLDER : LUDO_HANDLE_NONE;
}
