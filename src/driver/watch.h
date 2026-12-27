/* The files a program is made of, looked at a few times a second for a save. There is one way
   for every system and every editor: a file's time and size, by its path, so a save that puts
   another file in its place counts too. */
#ifndef LUDO_DRIVER_WATCH_H
#define LUDO_DRIVER_WATCH_H

#include "ludo_arena.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct watched watched;

/* All zero is one that watches nothing. */
typedef struct watch {
    ludo_arena arena;
    watched *files;
    size_t count;
    size_t capacity;
    bool folders; /* they count too: set it when a file may be missing from one */
    uint64_t looked;
    bool unsettled; /* the last look found a change */
    uint64_t saved; /* when the newest change was made, by ludo_platform_now's clock */
} watch;

/* Starts the list again. What was seen to change stays seen. */
void watch_nothing(watch *w);

/* Adds a file, as it is now: call it before the file is read, so that a save in between is
   not missed. One that is not there counts as saved once it is. The first parameter is a
   watch, for load.h's observer. A file there is no memory for is not watched. */
void watch_file(void *w, const char *path);

/* The same for a folder, whose time is another when what is in it is. It counts only while
   `folders` is set, because an editor also puts files there that are none of the program's. */
void watch_folder(void *w, const char *path);

/* Whether something was saved. True once for a save, and only when a second look finds nothing
   more to have changed, because an editor may still have been writing at the first. Between
   looks it costs nothing: call it every turn. */
bool watch_look(watch *w, uint64_t now);

/* Whether this file was saved since the last time it was asked for: once watch_look was true. */
bool watch_took(watch *w, const char *path);

void watch_end(watch *w);

#endif
