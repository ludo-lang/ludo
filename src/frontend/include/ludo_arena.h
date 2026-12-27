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
/* The same for bytes: room for so many more of them after the count there are. */
void *ludo_arena_widen(ludo_arena *arena, void *bytes, size_t count, size_t more, size_t *capacity);
/* A copy of the text, with a NUL after it. NULL when there is no room. */
char *ludo_arena_text(ludo_arena *arena, const char *text, size_t length);
void ludo_arena_destroy(ludo_arena *arena);
/* Gives an arena back and leaves it empty. Where LUDO_ARENA_POISON is defined,
   as `make check` does, its bytes are overwritten and held in retired until
   ludo_arena_bury, so a stale read finds LUDO_ARENA_DEAD and never what the next
   allocation wrote there, and a stale write is found by the burial, which
   aborts. This needs no sanitizer: the pinned zig cc links no ASan. */
#define LUDO_ARENA_DEAD 0xDB
void ludo_arena_retire(ludo_arena *arena, ludo_arena *retired);
void ludo_arena_bury(ludo_arena *retired);
/* The bytes its blocks have room for, used or not. */
size_t ludo_arena_size(const ludo_arena *arena);

#endif
