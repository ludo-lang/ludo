#include "watch.h"

#include "ludo_platform.h"

#include <string.h>

enum { LOOK_NS = 100000000 };

struct watched {
    const char *path;
    bool folder;
    bool there;
    bool saved; /* and watch_took was not asked since */
    ludo_file_stamp stamp;
};

/* Whether it is another file than it was, or was written again. */
static bool changed(watched *it) {
    ludo_file_stamp stamp = {0};
    const bool there = ludo_platform_file_stamp(it->path, &stamp);
    const bool same =
        there == it->there && stamp.modified == it->stamp.modified && stamp.size == it->stamp.size;
    it->there = there;
    it->stamp = stamp;
    return !same;
}

void watch_nothing(watch *w) {
    ludo_arena_destroy(&w->arena);
    w->arena = (ludo_arena){0};
    w->files = NULL;
    w->count = 0;
    w->capacity = 0;
    w->folders = false;
}

static void add(watch *w, const char *path, bool folder) {
    const size_t size = strlen(path) + 1;
    char *kept = ludo_arena_alloc(&w->arena, size);
    watched *files = ludo_arena_grow(&w->arena, w->files, w->count, &w->capacity, sizeof *files);
    if (kept == NULL || files == NULL) {
        return;
    }
    memcpy(kept, path, size);
    w->files = files;
    files[w->count] = (watched){.path = kept, .folder = folder};
    (void)changed(&files[w->count++]);
}

void watch_file(void *w, const char *path) { add(w, path, false); }

void watch_folder(void *w, const char *path) { add(w, path, true); }

/* A file can carry an older time than its save, when it was moved into place. It was not there
   at the look before, so the save is no older than that. */
static uint64_t saved_when(const watch *w, const watched *it, uint64_t now) {
    const uint64_t age = it->there ? it->stamp.age : 0;
    const uint64_t when = age < now ? now - age : 0;
    return when > w->looked ? when : w->looked;
}

bool watch_look(watch *w, uint64_t now) {
    if (now < w->looked + LOOK_NS) {
        return false;
    }
    bool any = false;
    for (size_t i = 0; i < w->count; i++) {
        if ((w->folders || !w->files[i].folder) && changed(&w->files[i])) {
            const uint64_t when = saved_when(w, &w->files[i], now);
            w->saved = any && w->saved > when ? w->saved : when;
            w->files[i].saved = true;
            any = true;
        }
    }
    const bool settled = w->unsettled && !any;
    w->unsettled = any;
    w->looked = now;
    return settled;
}

bool watch_took(watch *w, const char *path) {
    bool took = false;
    for (size_t i = 0; i < w->count; i++) {
        if (w->files[i].saved && strcmp(w->files[i].path, path) == 0) {
            w->files[i].saved = false;
            took = true;
        }
    }
    return took;
}

void watch_end(watch *w) { ludo_arena_destroy(&w->arena); }
