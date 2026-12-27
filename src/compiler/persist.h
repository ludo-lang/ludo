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

/* The `persist` of the old list that has a new one's name, or NULL. */
const ir_global *ludo_persist_before(const ir_program *old, const ir_program *now,
                                     const ir_global *it);

/* Whether it is of the same type too, and so goes on as it is. */
bool ludo_persist_goes_on(const ir_program *old, const ir_global *was, const ir_program *now,
                          const ir_global *it);

/* What the new value keeps of an old one of another type, over what its initialiser gave it (ch5
   5.7): each field of the same name and structure, in the structs inside it too. All else is
   fresh, and whole: an array, a List or a sum type of which any part changed. A List that is kept
   has the old one's items, and not a copy of them. */
void ludo_persist_carry_over(const ir_program *old, const ir_global *was, const uint8_t *from,
                             const ir_program *now, const ir_global *it, uint8_t *to);

/* Zeroed. NULL when there is no memory. */
persist *ludo_persist_make(const ir_global *of);
void ludo_persist_free(persist *it);

#endif
