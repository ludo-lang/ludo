#ifndef LUDO_ARENA_H
#define LUDO_ARENA_H

#include <stddef.h>

/* Memory given back all at once (#130), for the libraries and their driver
   alike: this is the one place that calls malloc. A zeroed arena is an empty
   one, and an allocation that has no room is NULL. */
typedef struct ludo_arena_block ludo_arena_block;
typedef struct ludo_arena {
    ludo_arena_block *head;
} ludo_arena;

void *ludo_arena_alloc(ludo_arena *arena, size_t size);
/* Room for one more item after the count there are: items itself while they are
   under *capacity, else a copy with twice the room. NULL when there is none. */
void *ludo_arena_grow(ludo_arena *arena, void *items, size_t count, size_t *capacity, size_t size);
void ludo_arena_destroy(ludo_arena *arena);

#endif
