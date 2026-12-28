/* What the program's Lists hold (ch3 11). A List of `heap`'s has its items in a block of its own;
   one of the frame's `scratch` has them in memory that every turn gives back whole (ch5 3.10).

   Nothing frees a block when a List grows, moves or is written over: the language has no
   destructor, and only the end of a turn has no local left that may hold a List. There the blocks
   that no `persist` and no top-level binding leads to are given back, in the turns where enough
   was taken for that to be worth the walk. The checker keeps a scratch List out of every other
   place (ch3 9.7.1), so the walk meets none.

   Private to src/compiler/. */
#ifndef LUDO_HEAP_H
#define LUDO_HEAP_H

#include "ir.h"
#include "support.h"

typedef struct heap_block {
    ludo_arena arena; /* this struct and the items */
    struct heap_block *next;
    bool reached; /* by the walk that is under way */
} heap_block;

typedef struct heap {
    heap_block *blocks;
    ludo_arena turn;    /* `scratch` */
    ludo_arena retired; /* what the last turn gave back (ludo_arena_retire) */
    uint64_t fresh;     /* bytes of the blocks taken since the last walk */
    uint64_t kept;      /* and of those it left */
    size_t allocations; /* the program's allocating calls so far (ludo_host_constants) */
} heap;

/* A List of `heap`'s with so many items, all zero. No allocating call of the program's. False when
   there is no memory. */
bool ludo_heap_make(heap *of, support_list *out, uint64_t count, uint64_t item_size,
                    uint64_t item_align);

struct build;

/* The Lists that a build's `persist` values and top-level bindings lead to, each before those in
   its items. False when a visit was, or when there was no memory to go on. */
typedef bool list_visit(void *context, const support_list *list, uint32_t item_size);
bool ludo_visit_lists(const struct build *it, list_visit *visit, void *context);

/* The end of a turn, a faulted one included, or of top level. always: walk also where little was
   taken. */
void ludo_heap_end_turn(heap *of, const struct build *plays, bool always);
void ludo_heap_free(heap *of);
size_t ludo_heap_size(const heap *of);

#endif
