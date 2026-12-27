/* The runner's side of ch4: scan `libs/` beside the entry file (8.1), follow
   each path reference, and hand the frontend a mapping that is already whole.
   No rule of the language is decided here. A file that is not there is left out
   of the mapping, and the frontend is what reports it. */
#include "load.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* A file or a directory is known by its absolute path, resolved as text, so
   two spellings of one path are one module. A symbolic link is another path. */
typedef struct source {
    const char *path;
    const char *shown; /* as the user would write it: what diagnostics name */
    const char *directory;
    const ludo_parsed_file *parsed;
} source;

typedef struct folder {
    const char *path;
    const char *shown;
    bool in_libs;
    bool scanned;
} folder;

typedef struct loader {
    loaded_program *program;
    const load_observer *observer; /* or NULL */
    source *sources;               /* in the order the session minted their ids */
    size_t source_count;
    size_t source_capacity;
    folder *folders;
    size_t folder_count;
    size_t folder_capacity;
    ludo_path_target *paths;
    size_t path_count;
    size_t path_capacity;
    ludo_asset_target *assets;
    size_t asset_count;
    size_t asset_capacity;
} loader;

static load_status failed(loader *l, const char *message, const char *path) {
    l->program->message = message;
    l->program->path = path;
    return LOAD_FAILED;
}

static load_status exhausted(loader *l) {
    return failed(l, "resource exhausted while loading", NULL);
}

static void *grow(loader *l, void *items, size_t count, size_t *capacity, size_t size) {
    return ludo_arena_grow(&l->program->arena, items, count, capacity, size);
}

char *read_file(ludo_arena *arena, const char *path, size_t *length) {
    /* fopen opens a directory on some hosts and then reports a size for it. */
    DIR *directory = opendir(path);
    if (directory != NULL) {
        (void)closedir(directory);
        return NULL;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    char *buffer = NULL;
    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
    }
    if (size >= 0 && fseek(f, 0, SEEK_SET) == 0) {
        buffer = ludo_arena_alloc(arena, (size_t)size + 1);
    }
    if (buffer != NULL && fread(buffer, 1, (size_t)size, f) != (size_t)size) {
        buffer = NULL;
    }
    (void)fclose(f);
    *length = size >= 0 ? (size_t)size : 0;
    return buffer;
}

/* ---- Paths ------------------------------------------------------------------ */

const char *join_path(ludo_arena *arena, const char *base, const char *rest, size_t length) {
    size_t used = strlen(base);
    char *out = ludo_arena_alloc(arena, used + length + 2);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, base, used + 1);
    if (length != 0 && rest[0] == '/') {
        used = 0;
        out[used++] = '/';
    }
    for (size_t at = 0; at < length;) {
        size_t end = at;
        while (end < length && rest[end] != '/') {
            end++;
        }
        size_t size = end - at;
        size_t last = used; /* where out's last segment starts */
        while (last != 0 && out[last - 1] != '/') {
            last--;
        }
        bool up = size == 2 && memcmp(rest + at, "..", 2) == 0;
        bool above = used - last == 2 && memcmp(out + last, "..", 2) == 0;
        if (up && used != 0 && !above) {
            used = last > 1 ? last - 1 : last; /* the root's own slash stays */
        } else if (size != 0 && !(size == 1 && rest[at] == '.')) {
            if (used != 0 && out[used - 1] != '/') {
                out[used++] = '/';
            }
            memcpy(out + used, rest + at, size);
            used += size;
        }
        at = end + 1;
    }
    out[used] = '\0';
    return out;
}

/* The file's name with no directory and no extension, which is what a `use`
   binds it as (ch4 3.4). */
const char *stem_of(ludo_arena *arena, const char *path) {
    const char *slash = strrchr(path, '/');
    const char *name = slash != NULL ? slash + 1 : path;
    const char *dot = strrchr(name, '.');
    size_t length = dot != NULL ? (size_t)(dot - name) : strlen(name);
    char *out = ludo_arena_alloc(arena, length + 1);
    if (out != NULL) {
        memcpy(out, name, length);
        out[length] = '\0';
    }
    return out;
}

const char *parent_of(ludo_arena *arena, const char *path) {
    return join_path(arena, path, "..", 2);
}

const char *asset_path(ludo_arena *arena, const ludo_checked_program *checked, ludo_node_id item) {
    ludo_node_id literal = checked->ast.nodes[item].first_child;
    while (literal != 0 && checked->ast.nodes[literal].kind != LUDO_AST_LITERAL) {
        literal = checked->ast.nodes[literal].next_sibling;
    }
    size_t length = 0;
    const char *text = ludo_program_text(checked, literal, &length);
    uint8_t *bytes = ludo_arena_alloc(arena, length + 1);
    const char *beside = parent_of(arena, ludo_program_module(checked, item)->file->name);
    if (bytes == NULL || beside == NULL) {
        return NULL;
    }
    length = ludo_literal_string(text, length, bytes);
    return join_path(arena, beside, (const char *)bytes, length);
}

/* path is directory, or is under it. Both are absolute. */
static bool inside(const char *directory, const char *path) {
    size_t length = strlen(directory);
    return strncmp(directory, path, length) == 0 &&
           (path[length] == '\0' || path[length] == '/' || directory[length - 1] == '/');
}

/* ---- Files and folders --------------------------------------------------------- */

static folder *find_folder(loader *l, const char *path) {
    for (size_t i = 0; i < l->folder_count; i++) {
        if (strcmp(l->folders[i].path, path) == 0) {
            return &l->folders[i];
        }
    }
    return NULL;
}

/* The folder at path, added if it is new. The pointer is good until the next. */
static folder *add_folder(loader *l, const char *path, const char *shown) {
    folder *known = path != NULL ? find_folder(l, path) : NULL;
    if (known != NULL || path == NULL || shown == NULL) {
        return known;
    }
    folder *grown = grow(l, l->folders, l->folder_count, &l->folder_capacity, sizeof *l->folders);
    if (grown == NULL) {
        return NULL;
    }
    l->folders = grown;
    l->folders[l->folder_count] = (folder){.path = path, .shown = shown};
    return &l->folders[l->folder_count++];
}

/* Parses the file at path once. *index is SIZE_MAX when no file is there. */
static load_status add_source(loader *l, const char *path, const char *shown, size_t *index) {
    *index = SIZE_MAX;
    if (path == NULL || shown == NULL) {
        return exhausted(l);
    }
    for (size_t i = 0; i < l->source_count; i++) {
        if (strcmp(l->sources[i].path, path) == 0) {
            *index = i;
            return LOAD_OK;
        }
    }
    size_t length = 0;
    if (l->observer != NULL) {
        l->observer->reading(l->observer->context, shown);
    }
    char *text = read_file(&l->program->arena, shown, &length);
    if (text == NULL) {
        return LOAD_OK;
    }
    const char *directory = parent_of(&l->program->arena, path);
    const ludo_parsed_file *parsed = NULL;
    const ludo_frontend_status status =
        ludo_parse_file(l->program->session, shown, text, length, &parsed);
    if (status == LUDO_FRONTEND_RESOURCE_LIMIT) {
        return failed(l, "blocks or brackets are nested more than 256 deep in", shown);
    }
    if (status != LUDO_FRONTEND_OK ||
        add_folder(l, directory, parent_of(&l->program->arena, shown)) == NULL) {
        return exhausted(l);
    }
    source *grown = grow(l, l->sources, l->source_count, &l->source_capacity, sizeof *l->sources);
    if (grown == NULL) {
        return exhausted(l);
    }
    l->sources = grown;
    l->sources[l->source_count] = (source){path, shown, directory, parsed};
    *index = l->source_count++;
    return LOAD_OK;
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* The names in a directory, sorted, because readdir's order is the disk's and
   ch4 7.5 lets nothing depend on it. No directory is an empty one. */
static bool list(loader *l, const char *path, const char ***names, size_t *count) {
    size_t capacity = 0;
    *names = NULL;
    *count = 0;
    DIR *directory = opendir(path[0] != '\0' ? path : ".");
    if (directory == NULL) {
        return true;
    }
    bool held = true;
    for (struct dirent *it = readdir(directory); held && it != NULL; it = readdir(directory)) {
        size_t length = strlen(it->d_name);
        if (strcmp(it->d_name, ".") == 0 || strcmp(it->d_name, "..") == 0) {
            continue;
        }
        *names = grow(l, *names, *count, &capacity, sizeof **names);
        char *name = ludo_arena_alloc(&l->program->arena, length + 1);
        held = *names != NULL && name != NULL;
        if (held) {
            memcpy(name, it->d_name, length + 1);
            (*names)[(*count)++] = name;
        }
    }
    (void)closedir(directory);
    if (*count > 1) {
        qsort(*names, *count, sizeof **names, by_name);
    }
    return held;
}

/* Every .ludo file of one folder, because any of them may carry its `library`
   line (ch4 2.2.1). */
static load_status scan(loader *l, const char *path, const char *shown) {
    folder *at = add_folder(l, path, shown);
    if (at == NULL) {
        return exhausted(l);
    }
    if (at->scanned) {
        return LOAD_OK;
    }
    at->scanned = true;
    shown = at->shown;
    const char **names = NULL;
    size_t count = 0;
    if (!list(l, shown, &names, &count)) {
        return exhausted(l);
    }
    ludo_arena *arena = &l->program->arena;
    for (size_t i = 0; i < count; i++) {
        size_t length = strlen(names[i]);
        size_t index = 0;
        if (length < 5 || strcmp(names[i] + length - 5, ".ludo") != 0) {
            continue;
        }
        const char *file = join_path(arena, shown, names[i], length);
        load_status status = add_source(l, join_path(arena, path, names[i], length), file, &index);
        if (status != LOAD_OK) {
            return status;
        }
        DIR *directory = index == SIZE_MAX ? opendir(file) : NULL;
        if (directory != NULL) {
            (void)closedir(directory);
        } else if (index == SIZE_MAX) {
            return failed(l, "cannot read", file); /* it may hold the claim */
        }
    }
    return LOAD_OK;
}

/* ch4 8.1, 8.2: each immediate subdirectory of `libs/`, and no deeper. */
static load_status scan_libs(loader *l, const char *beside, const char *shown) {
    ludo_arena *arena = &l->program->arena;
    const char *libs = join_path(arena, beside, "libs", 4);
    const char *libs_shown = join_path(arena, shown, "libs", 4);
    const char **names = NULL;
    size_t count = 0;
    if (libs_shown != NULL && l->observer != NULL) {
        l->observer->listing(l->observer->context, libs_shown);
    }
    if (libs == NULL || libs_shown == NULL || !list(l, libs_shown, &names, &count)) {
        return exhausted(l);
    }
    for (size_t i = 0; i < count; i++) {
        size_t length = strlen(names[i]);
        const char *path = join_path(arena, libs, names[i], length);
        const char *name = join_path(arena, libs_shown, names[i], length);
        if (path == NULL || name == NULL) {
            return exhausted(l);
        }
        DIR *directory = opendir(name);
        if (directory == NULL) {
            continue; /* a file beside the libraries */
        }
        (void)closedir(directory);
        if (l->observer != NULL) {
            l->observer->listing(l->observer->context, name);
        }
        load_status status = scan(l, path, name);
        if (status != LOAD_OK) {
            return status;
        }
        find_folder(l, path)->in_libs = true;
    }
    return LOAD_OK;
}

/* Whether a path crosses into or out of a library (ch4 3.2, 3.6) turns on the
   claims of the folders it leaves and enters, so those are read. A path that
   stays in one folder reads nothing. to is the folder the path leads to. */
static load_status scan_between(loader *l, const source *from, const char *to,
                                const char *to_shown) {
    ludo_arena *arena = &l->program->arena;
    const char *common = from->directory;
    const char *shown = parent_of(arena, from->shown);
    load_status status = LOAD_OK;
    while (status == LOAD_OK && common != NULL && !inside(common, to)) {
        status = scan(l, common, shown);
        common = parent_of(arena, common);
        shown = shown != NULL ? parent_of(arena, shown) : NULL;
    }
    const char *path = to;
    shown = to_shown;
    while (status == LOAD_OK && common != NULL && path != NULL && strcmp(path, common) != 0) {
        status = scan(l, path, shown);
        path = parent_of(arena, path);
        shown = shown != NULL ? parent_of(arena, shown) : NULL;
    }
    return status == LOAD_OK && (common == NULL || path == NULL) ? exhausted(l) : status;
}

/* The folder a declared asset's path leads to (ch5 8.2). The asset itself is
   not looked for: what one is on disk is the runner's. */
static load_status follow_asset(loader *l, const source *from, ludo_node_id item) {
    ludo_arena *arena = &l->program->arena;
    const ludo_ast *ast = &from->parsed->ast;
    ludo_node_id path = ast->nodes[ast->nodes[item].first_child].next_sibling;
    size_t length = 0;
    const char *key = ludo_node_text(from->parsed, path, &length);
    if (path == 0 || length < 3 || key[0] != '"' || memchr(key, '\0', length) != NULL) {
        return LOAD_OK; /* a storage slot, or reported by the parser */
    }
    const char *beside = parent_of(arena, from->shown);
    const char *file = join_path(arena, from->directory, key + 1, length - 2);
    const char *shown = beside != NULL ? join_path(arena, beside, key + 1, length - 2) : NULL;
    const char *directory = file != NULL ? parent_of(arena, file) : NULL;
    const char *directory_shown = shown != NULL ? parent_of(arena, shown) : NULL;
    if (directory == NULL || directory_shown == NULL) {
        return exhausted(l);
    }
    load_status status = scan_between(l, from, directory, directory_shown);
    if (status != LOAD_OK) {
        return status;
    }
    ludo_asset_target *grown =
        grow(l, l->assets, l->asset_count, &l->asset_capacity, sizeof *l->assets);
    const folder *found = add_folder(l, directory, directory_shown);
    if (grown == NULL || found == NULL) {
        return exhausted(l);
    }
    l->assets = grown;
    l->assets[l->asset_count++] =
        (ludo_asset_target){from->parsed->id, item, (size_t)(found - l->folders) + 1};
    return LOAD_OK;
}

/* The files one file's path references name (ch4 3.4): relative to the file's
   own directory, and one file each. */
static load_status follow_paths(loader *l, size_t index) {
    source from = l->sources[index];
    const ludo_ast *ast = &from.parsed->ast;
    ludo_arena *arena = &l->program->arena;
    for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
         it = ast->nodes[it].next_sibling) {
        if (ast->nodes[it].kind == LUDO_AST_EXTERN_ITEM) {
            load_status followed = follow_asset(l, &from, it);
            if (followed != LOAD_OK) {
                return followed;
            }
            continue;
        }
        size_t length = 0;
        const char *key = ludo_node_text(from.parsed, it, &length);
        if (ast->nodes[it].kind != LUDO_AST_USE || length < 4 || key[1] != '.' ||
            !(key[2] == '/' || (key[2] == '.' && key[3] == '/')) ||
            memchr(key, '\0', length) != NULL) {
            continue; /* a library name, which the scan of `libs/` answers */
        }
        const char *beside = parent_of(arena, from.shown);
        if (beside == NULL) {
            return exhausted(l);
        }
        size_t target = 0;
        load_status status = add_source(l, join_path(arena, from.directory, key + 1, length - 2),
                                        join_path(arena, beside, key + 1, length - 2), &target);
        if (status == LOAD_OK && target != SIZE_MAX) {
            source to = l->sources[target];
            status = scan_between(l, &from, to.directory, parent_of(arena, to.shown));
            ludo_path_target *grown =
                grow(l, l->paths, l->path_count, &l->path_capacity, sizeof *l->paths);
            if (grown == NULL) {
                return exhausted(l);
            }
            l->paths = grown;
            l->paths[l->path_count++] = (ludo_path_target){from.parsed->id, it, to.parsed->id};
        }
        if (status != LOAD_OK) {
            return status;
        }
    }
    return LOAD_OK;
}

static load_status supply(loader *l) {
    loaded_program *program = l->program;
    ludo_directory *directories =
        ludo_arena_alloc(&program->arena, (l->folder_count + 1) * sizeof *directories);
    size_t *directory_of =
        ludo_arena_alloc(&program->arena, (l->source_count + 1) * sizeof *directory_of);
    const char **names = ludo_arena_alloc(&program->arena, (l->source_count + 1) * sizeof *names);
    if (directories == NULL || directory_of == NULL || names == NULL) {
        return exhausted(l);
    }
    for (size_t i = 0; i < l->folder_count; i++) {
        directories[i] = (ludo_directory){.in_libs = l->folders[i].in_libs};
        size_t nearest = 0;
        for (size_t k = 0; k < l->folder_count; k++) {
            size_t length = strlen(l->folders[k].path);
            if (k != i && length > nearest && inside(l->folders[k].path, l->folders[i].path)) {
                nearest = length;
                directories[i].parent = k + 1;
            }
        }
    }
    for (size_t i = 0; i < l->source_count; i++) {
        directory_of[i] = (size_t)(find_folder(l, l->sources[i].directory) - l->folders) + 1;
        names[i] = stem_of(&program->arena, l->sources[i].path);
        if (names[i] == NULL) {
            return exhausted(l);
        }
    }
    ludo_module_mapping mapping = {.directories = directories,
                                   .directory_count = l->folder_count,
                                   .directory_of = directory_of,
                                   .module_names = names,
                                   .file_count = l->source_count,
                                   .paths = l->paths,
                                   .path_count = l->path_count,
                                   .assets = l->assets,
                                   .asset_count = l->asset_count};
    ludo_frontend_status status = ludo_session_supply(
        program->session, &mapping, &program->diagnostics, &program->diagnostic_count);
    if (status == LUDO_FRONTEND_MISUSE && program->diagnostic_count != 0) {
        return LOAD_REJECTED;
    }
    return status == LUDO_FRONTEND_OK ? LOAD_OK : exhausted(l);
}

/* Windows writes `C:\dir`; every path here is split at `/`. */
static void split_at_slashes(char *path) {
    for (char *it = path; *it != '\0'; it++) {
        *it = *it == '\\' ? '/' : *it;
    }
}

static const char *working_directory(ludo_arena *arena) {
    enum { LONGEST = 32768 }; /* Windows' own limit, and past what POSIX hosts use */
    char *buffer = ludo_arena_alloc(arena, LONGEST);
    if (buffer == NULL || getcwd(buffer, LONGEST) == NULL) {
        return NULL;
    }
    if (buffer[0] != '/') {
        split_at_slashes(buffer);
    }
    return buffer;
}

/* The entry file as it was typed, except that Windows, whose working directory has a
   drive and no leading slash, also takes `\` and a path from a drive's root. */
static const char *entry_from(ludo_arena *arena, const char **here, const char *entry) {
    if ((*here)[0] == '/') {
        return entry;
    }
    const size_t length = strlen(entry);
    char *out = ludo_arena_alloc(arena, length + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, entry, length + 1);
    split_at_slashes(out);
    if (length > 2 && out[1] == ':' && out[2] == '/') {
        *here = "";
    }
    return out;
}

load_status load_program(const char *entry, const load_observer *observer, loaded_program *out) {
    *out = (loaded_program){0};
    loader l = {.program = out, .observer = observer};
    if (ludo_session_create(&out->session) != LUDO_FRONTEND_OK) {
        return exhausted(&l);
    }
    const char *here = working_directory(&out->arena);
    if (here == NULL) {
        return failed(&l, "cannot name the working directory", NULL);
    }
    entry = entry_from(&out->arena, &here, entry);
    if (entry == NULL) {
        return exhausted(&l);
    }
    size_t index = 0;
    load_status status =
        add_source(&l, join_path(&out->arena, here, entry, strlen(entry)), entry, &index);
    if (status != LOAD_OK || index == SIZE_MAX) {
        return status != LOAD_OK ? status : failed(&l, "cannot read", entry);
    }
    out->entry = l.sources[0].parsed;
    out->entry_path = l.sources[0].path;
    status = scan_libs(&l, l.sources[0].directory, parent_of(&out->arena, entry));
    /* The list grows as it is read; every file loaded has its paths followed. */
    for (size_t i = 0; i < l.source_count && status == LOAD_OK; i++) {
        status = follow_paths(&l, i);
    }
    return status == LOAD_OK ? supply(&l) : status;
}

void unload_program(loaded_program *program) {
    ludo_session_destroy(program->session);
    ludo_arena_destroy(&program->arena);
    *program = (loaded_program){0};
}
