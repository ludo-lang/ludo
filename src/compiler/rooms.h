/* Memory for what a function has that is too large for the stack (x64_frames.c). A function
   takes one room as it starts, for all of that, and gives it back as it returns, so the rooms are
   a stack too. One that was given back stays for the next call at its depth: a frame that needs
   the same as the one before asks the system for nothing. Private to src/compiler/. */
#ifndef LUDO_ROOMS_H
#define LUDO_ROOMS_H

#include "ludo_arena.h"

#include <stdint.h>

typedef struct room {
    ludo_arena arena;
    uint8_t *bytes;
    uint64_t size;
} room;

typedef struct rooms {
    ludo_arena arena; /* the list */
    room *items;
    size_t count;
    size_t capacity;
    size_t used;    /* by the calls that are running */
    uint64_t total; /* of all their sizes */
} rooms;

void ludo_rooms_free(rooms *it);

#endif
