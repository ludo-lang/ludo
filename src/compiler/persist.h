/* `persist` across builds (ch5 5): which declaration of a new build is one of the old, and the
   memory that both then use. persist.c compares types, and run.c swaps the builds.
   Private to src/compiler/. */
#ifndef LUDO_PERSIST_H
#define LUDO_PERSIST_H

#include "ir.h"

/* One declaration's value. It has memory of its own, which does not move while it is kept, so
   that an address into it holds across reloads. */
typedef struct persist {
    ludo_arena arena; /* this struct and the value. What its Lists hold is the heap's */
    uint8_t *bytes;
    uint32_t size;
} persist;

/* Whether two types are built alike, each in its own program: ch5 5.7's structural hash,
   compared and not hashed. A type's ids and nodes are its session's, so nothing of them counts,
   and neither does a declared type's name. The names and the order of fields and of variants
   do, all the way down. What has no known structure is like nothing, and starts fresh. */
bool ludo_same_structure(const ludo_checked_program *a, ludo_type_id x,
                         const ludo_checked_program *b, ludo_type_id y);

/* The `persist` of the list that a new one continues: of that name, that structure and that
   layout. NULL when it is new, or its type changed. */
const ir_global *ludo_persist_before(const ir_program *old, const ir_program *now,
                                     const ir_global *it);

/* Zeroed. NULL when there is no memory. */
persist *ludo_persist_make(const ir_global *of);
void ludo_persist_free(persist *it);

#endif
