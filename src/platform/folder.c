/* A tool's folder (ch6 8.19 to 8.29): what is in it, and what its files hold. The disk is asked at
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

/* ---- Finding a file (ch6 8.21) ------------------------------------------------------- */

/* The real path of a tool's folder, which has no separator at its end: the root of a disk has. */
static ludo_file_status real_root(ludo_arena *arena, const char *path, char **real) {
    const ludo_file_status found = ludo_target_real_path(arena, path, real);
    const size_t length = found == LUDO_FILE_OK ? SDL_strlen(*real) : 0;
    if (length != 0 && (*real)[length - 1] == ludo_target_separator) {
        (*real)[length - 1] = '\0';
    }
    return found;
}

/* The nearest folder above this path that is there, and its real path. Cuts the path. */
static ludo_file_status nearest(const platform_folder *folder, ludo_arena *arena, char *path,
                                char **real) {
    const size_t root = SDL_strlen(folder->root);
    for (;;) {
        *SDL_strrchr(path, ludo_target_separator) = '\0';
        if (SDL_strlen(path) <= root) {
            break;
        }
        const ludo_file_status found = ludo_target_real_path(arena, path, real);
        if (found != LUDO_FILE_MISSING) {
            return found;
        }
    }
    const char *open = joined(arena, folder->root, "", 0); /* the root of a disk needs the end */
    return open != NULL ? real_root(arena, open, real) : LUDO_FILE_NO_MEMORY;
}

/* What nothing at this path is: the nearest folder says whether a link had led out by then, so a
   tool learns nothing of what is outside. Cuts the path. */
static ludo_file_status missing_or_outside(const platform_folder *folder, ludo_arena *arena,
                                           char *path) {
    char *real = NULL;
    const ludo_file_status found = nearest(folder, arena, path, &real);
    if (found == LUDO_FILE_OK && !is_under(folder->root, real)) {
        return LUDO_FILE_OUTSIDE;
    }
    return found == LUDO_FILE_NO_MEMORY ? found : LUDO_FILE_MISSING;
}

/* The path as the system has it, and the real one of what is there, which is in the folder. Every
   call begins with this. LUDO_FILE_MISSING with no *asked is about the path itself. */
static ludo_file_status locate(const platform_folder *folder, ludo_arena *arena,
                               const uint8_t *path, size_t len, char **asked, char **real) {
    *asked = NULL;
    const ludo_file_status written = ludo_file_path_status(path, len);
    if (written != LUDO_FILE_OK) {
        return written;
    }
    if (leads_elsewhere(path, len)) {
        return LUDO_FILE_OUTSIDE;
    }
    *asked = joined(arena, folder->root, (const char *)path, len);
    if (*asked == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    const ludo_file_status found = ludo_target_real_path(arena, *asked, real);
    return found == LUDO_FILE_OK && !is_under(folder->root, *real) ? LUDO_FILE_OUTSIDE : found;
}

static bool is_file(const char *path, SDL_PathInfo *info) {
    return SDL_GetPathInfo(path, info) && info->type == SDL_PATHTYPE_FILE;
}

/* The real path of the file that is there, and what the system says of it. */
static ludo_file_status find_file(const platform_folder *folder, ludo_arena *arena,
                                  const uint8_t *path, size_t len, char **real,
                                  SDL_PathInfo *info) {
    char *asked = NULL;
    const ludo_file_status found = locate(folder, arena, path, len, &asked, real);
    if (found == LUDO_FILE_MISSING && asked != NULL) {
        return missing_or_outside(folder, arena, asked);
    }
    return found != LUDO_FILE_OK || is_file(*real, info) ? found : LUDO_FILE_MISSING;
}

/* ---- Reading (ch6 8.23) -------------------------------------------------------------- */

/* The bytes are in folder->read until the next one. */
static ludo_file_status load(platform_folder *folder, const char *path, uint64_t size,
                             const uint8_t **bytes, size_t *len) {
    uint8_t *room = size < SIZE_MAX ? ludo_arena_alloc(&folder->read, (size_t)size + 1) : NULL;
    if (room == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    SDL_IOStream *file = SDL_IOFromFile(path, "rb");
    if (file == NULL) {
        return LUDO_FILE_FAILED;
    }
    *len = SDL_ReadIO(file, room, (size_t)size);
    *bytes = room;
    const bool failed = *len < size && SDL_GetIOStatus(file) == SDL_IO_STATUS_ERROR;
    (void)SDL_CloseIO(file);
    return failed ? LUDO_FILE_FAILED : LUDO_FILE_OK;
}

static ludo_file_status host_read_file(void *context, ludo_folder_id id, const uint8_t *path,
                                       size_t path_len, const uint8_t **bytes, size_t *len) {
    platform_folder *folder = &((ludo_platform *)context)->folder;
    char *real = NULL;
    SDL_PathInfo info;
    (void)id;
    ludo_arena_destroy(&folder->read);
    folder->read = (ludo_arena){0};
    const ludo_file_status found = find_file(folder, &folder->read, path, path_len, &real, &info);
    return found == LUDO_FILE_OK ? load(folder, real, info.size, bytes, len) : found;
}

/* ---- Versions (ch6 8.27) ------------------------------------------------------------- */

/* The record of the path that a program asked about, which is made when there is none. */
static platform_file_version *version_of(platform_folder *folder, const uint8_t *path, size_t len) {
    for (size_t i = 0; i < folder->version_count; i++) {
        platform_file_version *it = &folder->versions[i];
        if (SDL_strlen(it->path) == len && SDL_memcmp(it->path, path, len) == 0) {
            return it;
        }
    }
    const char *kept = ludo_arena_text(&folder->version_memory, (const char *)path, len);
    platform_file_version *versions =
        ludo_arena_grow(&folder->version_memory, folder->versions, folder->version_count,
                        &folder->version_capacity, sizeof *versions);
    if (kept == NULL || versions == NULL) {
        return NULL;
    }
    folder->versions = versions;
    versions[folder->version_count] = (platform_file_version){.path = kept};
    return &versions[folder->version_count++];
}

static bool is_at(const platform_file_version *it, const char *real) {
    return it->real != NULL && SDL_strcmp(it->real, real) == 0;
}

static bool is_as_seen(const platform_file_version *it, const SDL_PathInfo *info) {
    return it->size == info->size && it->modified == info->modify_time &&
           it->created == info->create_time;
}

static void see(platform_folder *folder, platform_file_version *it, const SDL_PathInfo *info) {
    it->version = ++folder->changes;
    it->size = info->size;
    it->modified = info->modify_time;
    it->created = info->create_time;
}

static ludo_file_status look(platform_folder *folder, platform_file_version *it, const char *real,
                             const SDL_PathInfo *info) {
    if (is_at(it, real) && is_as_seen(it, info)) {
        return LUDO_FILE_OK;
    }
    if (!is_at(it, real)) { /* the first time, or a link leads elsewhere now, or it was gone */
        it->real = ludo_arena_text(&folder->version_memory, real, SDL_strlen(real));
        if (it->real == NULL) {
            return LUDO_FILE_NO_MEMORY;
        }
    }
    see(folder, it, info);
    return LUDO_FILE_OK;
}

static ludo_file_status host_file_version(void *context, ludo_folder_id id, const uint8_t *path,
                                          size_t path_len, uint64_t *version) {
    platform_folder *folder = &((ludo_platform *)context)->folder;
    ludo_arena passing = {0};
    char *real = NULL;
    SDL_PathInfo info;
    (void)id;
    ludo_file_status status = find_file(folder, &passing, path, path_len, &real, &info);
    if (status == LUDO_FILE_OK || status == LUDO_FILE_MISSING) {
        platform_file_version *it = version_of(folder, path, path_len);
        if (it == NULL) {
            status = LUDO_FILE_NO_MEMORY;
        } else if (status == LUDO_FILE_MISSING) {
            it->real = NULL;
        } else {
            status = look(folder, it, real, &info);
            *version = it->version;
        }
    }
    ludo_arena_destroy(&passing);
    return status;
}

/* Two writes in one tick of the disk's clock look alike, so the program's own are counted here. */
static void note_write(platform_folder *folder, const char *real) {
    SDL_PathInfo info = {0};
    (void)SDL_GetPathInfo(real, &info);
    for (size_t i = 0; i < folder->version_count; i++) {
        if (is_at(&folder->versions[i], real)) {
            see(folder, &folder->versions[i], &info);
        }
    }
}

/* The file is no longer at this path, or another one may be: what is there next is another version,
   though the system may say the same of it. */
static void forget(platform_folder *folder, const char *real) {
    for (size_t i = 0; i < folder->version_count; i++) {
        if (is_at(&folder->versions[i], real)) {
            folder->versions[i].real = NULL;
        }
    }
}

/* ---- Writing (ch6 8.26) -------------------------------------------------------------- */

/* Makes the folders that this path has after its first `from` bytes. */
static bool make_folders(char *path, size_t from) {
    for (char *it = path + from; *it != '\0'; it++) {
        if (*it == ludo_target_separator) {
            *it = '\0';
            const bool made = SDL_CreateDirectory(path);
            *it = ludo_target_separator;
            if (!made) {
                return false;
            }
        }
    }
    return true;
}

/* Where a file goes that is not there yet. Makes the folders for it. */
static ludo_file_status new_place(const platform_folder *folder, ludo_arena *arena,
                                  const char *asked, char **place) {
    char *above = ludo_arena_text(arena, asked, SDL_strlen(asked));
    if (above == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    char *real = NULL;
    const ludo_file_status found = nearest(folder, arena, above, &real);
    if (found != LUDO_FILE_OK) {
        return found;
    }
    if (!is_under(folder->root, real)) {
        return LUDO_FILE_OUTSIDE;
    }
    const char *rest = asked + SDL_strlen(above) + 1;
    const char *end = SDL_strchr(rest, ludo_target_separator);
    const char *next =
        joined(arena, real, rest, end != NULL ? (size_t)(end - rest) : SDL_strlen(rest));
    *place = joined(arena, real, rest, SDL_strlen(rest));
    if (next == NULL || *place == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    if (ludo_target_is_taken(arena, next) || ludo_target_is_taken(arena, *place)) {
        return LUDO_FILE_MISSING; /* by a link that leads to nothing, which is not followed */
    }
    return make_folders(*place, SDL_strlen(real) + 1) ? LUDO_FILE_OK : LUDO_FILE_FAILED;
}

/* Where the bytes go: the real path of what is there, or of what will be. */
static ludo_file_status place_of(const platform_folder *folder, ludo_arena *arena,
                                 const uint8_t *path, size_t len, char **place) {
    char *asked = NULL;
    SDL_PathInfo info;
    const ludo_file_status found = locate(folder, arena, path, len, &asked, place);
    if (found == LUDO_FILE_MISSING && asked != NULL) {
        return new_place(folder, arena, asked, place);
    }
    return found != LUDO_FILE_OK || is_file(*place, &info) ? found : LUDO_FILE_FAILED;
}

/* A path in the same folder that nothing has. Its dot keeps it out of a listing. */
static ludo_file_status spare_path(ludo_arena *arena, const char *place, char **spare) {
    static const char longest[] = ".ludo-new-999"; /* each before it is one that a crash left */
    const size_t folder = (size_t)(SDL_strrchr(place, ludo_target_separator) - place) + 1;
    *spare = ludo_arena_alloc(arena, folder + sizeof longest);
    if (*spare == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    SDL_memcpy(*spare, place, folder);
    for (int i = 1; i <= 999; i++) {
        (void)SDL_snprintf(*spare + folder, sizeof longest, ".ludo-new-%d", i);
        if (!ludo_target_is_taken(arena, *spare)) {
            return LUDO_FILE_OK;
        }
    }
    return LUDO_FILE_FAILED;
}

static ludo_file_status host_write_file(void *context, ludo_folder_id id, const uint8_t *path,
                                        size_t path_len, const uint8_t *bytes, size_t len) {
    platform_folder *folder = &((ludo_platform *)context)->folder;
    ludo_arena passing = {0};
    char *place = NULL;
    char *spare = NULL;
    (void)id;
    ludo_file_status status = place_of(folder, &passing, path, path_len, &place);
    if (status == LUDO_FILE_OK) {
        status = spare_path(&passing, place, &spare);
    }
    if (status == LUDO_FILE_OK) {
        status = ludo_target_save(&passing, spare, place, bytes, len);
    }
    if (status == LUDO_FILE_OK) {
        note_write(folder, place);
    }
    ludo_arena_destroy(&passing);
    return status;
}

/* ---- Deleting and renaming (ch6 8.28, 8.29) ------------------------------------------- */

static ludo_file_status host_delete_file(void *context, ludo_folder_id id, const uint8_t *path,
                                         size_t path_len) {
    platform_folder *folder = &((ludo_platform *)context)->folder;
    ludo_arena passing = {0};
    char *real = NULL;
    SDL_PathInfo info;
    (void)id;
    ludo_file_status status = find_file(folder, &passing, path, path_len, &real, &info);
    if (status == LUDO_FILE_OK) {
        status = ludo_target_delete(&passing, real);
    }
    if (status == LUDO_FILE_OK) {
        forget(folder, real);
    }
    ludo_arena_destroy(&passing);
    return status;
}

static const char *last_name(const char *path) {
    return SDL_strrchr(path, ludo_target_separator) + 1;
}

/* Where the file `from` goes. Where a file is found by its name in any case, the one that is there
   may be `from` itself, which is then in nobody's way. */
static ludo_file_status free_place(const platform_folder *folder, ludo_arena *arena,
                                   const char *from, const uint8_t *to, size_t len, char **place) {
    char *asked = NULL;
    char *there = NULL;
    const ludo_file_status found = locate(folder, arena, to, len, &asked, &there);
    if (found == LUDO_FILE_MISSING && asked != NULL) {
        return new_place(folder, arena, asked, place);
    }
    if (found != LUDO_FILE_OK) {
        return found;
    }
    const char *name = last_name(asked);
    const char *old = last_name(from);
    if (SDL_strcmp(there, from) != 0 || SDL_strcmp(name, old) == 0 ||
        SDL_strcasecmp(name, old) != 0) {
        return LUDO_FILE_FAILED;
    }
    const char *above = ludo_arena_text(arena, from, (size_t)(old - from) - 1);
    *place = above != NULL ? joined(arena, above, name, SDL_strlen(name)) : NULL;
    return *place != NULL ? LUDO_FILE_OK : LUDO_FILE_NO_MEMORY;
}

static ludo_file_status host_rename_file(void *context, ludo_folder_id id, const uint8_t *path,
                                         size_t path_len, const uint8_t *to, size_t to_len) {
    platform_folder *folder = &((ludo_platform *)context)->folder;
    ludo_arena passing = {0};
    char *real = NULL;
    char *place = NULL;
    SDL_PathInfo info;
    (void)id;
    ludo_file_status status = find_file(folder, &passing, path, path_len, &real, &info);
    if (status == LUDO_FILE_OK) {
        status = free_place(folder, &passing, real, to, to_len, &place);
    }
    if (status == LUDO_FILE_OK) {
        status = ludo_target_rename(&passing, real, place);
    }
    if (status == LUDO_FILE_OK) {
        forget(folder, real);
        forget(folder, place);
    }
    ludo_arena_destroy(&passing);
    return status;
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
    if (real_root(&p->arena, p->config.folder, &root) != LUDO_FILE_OK) {
        return SDL_SetError("there is no folder %s", p->config.folder);
    }
    p->folder.root = root;
    return true;
}

void ludo_folder_close(ludo_platform *p) {
    ludo_folder_restart(p);
    ludo_arena_destroy(&p->folder.read);
    ludo_arena_destroy(&p->folder.version_memory);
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
    host->write_file = host_write_file;
    host->file_version = host_file_version;
    host->delete_file = host_delete_file;
    host->rename_file = host_rename_file;
    constants->folder = p->folder.root != NULL ? LUDO_FOLDER : LUDO_HANDLE_NONE;
}
