#include "heap.h"
#include "run.h"

/* A block is at least what an arena takes from the system for it. That a List has more room than
   was asked is not observable (ch3 11.8). */
enum { ARENA_LEAST = 8192, BLOCK_LEAST = ARENA_LEAST - 128 };
_Static_assert(sizeof(heap_block) <= 64, "a least block does not fit in what an arena takes");

/* A walk is worth it once so much was taken, and as much as is held. */
#define WORTH_A_WALK ((uint64_t)256 * 1024)

/* No machine has it, and a sum of two such sizes still fits. */
#define ITEMS_MAX ((uint64_t)1 << 40u)

/* ---- Taking ----------------------------------------------------------------------------- */

typedef struct item_layout {
    uint64_t size;
    uint64_t align;
} item_layout;

static void *aligned(uint8_t *at, uint64_t align) {
    return at + (align - (uintptr_t)at % align) % align;
}

/* A block's items, with *size as what there is of it. */
static uint8_t *take_block(heap *of, uint64_t *size, heap_block **out) {
    ludo_arena arena = {0};
    *size = *size > BLOCK_LEAST ? *size : BLOCK_LEAST;
    heap_block *made = ludo_arena_alloc(&arena, sizeof *made + (size_t)*size);
    if (made == NULL) {
        return NULL;
    }
    *made = (heap_block){.arena = arena, .next = of->blocks};
    of->blocks = made;
    of->fresh += ludo_arena_size(&arena);
    *out = made;
    return (uint8_t *)(made + 1);
}

/* Gives a List other memory, with room for so many items, and copies those it has. False, and the
   List as it was, when there is none. */
static bool take(heap *of, support_list *list, uint64_t room, item_layout item, bool is_scratch) {
    if (item.size != 0 && room > ITEMS_MAX / item.size) {
        return false;
    }
    uint64_t size = room * item.size + item.align;
    heap_block *block = NULL;
    uint8_t *made =
        is_scratch ? ludo_arena_alloc(&of->turn, (size_t)size) : take_block(of, &size, &block);
    if (made == NULL) {
        return false;
    }
    made = aligned(made, item.align);
    if (list->count != 0 && item.size != 0) {
        memcpy(made, list->items, (size_t)(list->count * item.size));
    }
    list->items = made;
    list->block = block;
    list->room = item.size != 0 ? (size - item.align) / item.size : room;
    return true;
}

bool ludo_heap_make(heap *of, support_list *out, uint64_t count, uint64_t item_size,
                    uint64_t item_align) {
    *out = (support_list){0};
    if (!take(of, out, count, (item_layout){item_size, item_align}, false)) {
        return false;
    }
    memset(out->items, 0, (size_t)(count * item_size));
    out->count = count;
    return true;
}

/* Each allocating call counts, also one that had the room (ch3 11.6). */
static bool is_granted(ludo_compiled *run) {
    return ++run->heap.allocations != run->constants->failing_allocation;
}

bool ludo_support_list_make(ludo_compiled *run, uint64_t *cells) {
    support_list *out = ludo_cell_address(cells[0]);
    const uint64_t count = cells[1];
    const item_layout item = {cells[2], cells[3]};
    support_list made = {0};
    const bool fits = is_granted(run) && take(&run->heap, &made, count, item, cells[4] != 0);
    if (fits) {
        /* The items are made after this, and a fault may leave some unmade. */
        memset(made.items, 0, (size_t)(count * item.size));
        made.count = count;
        *out = made;
    }
    cells[0] = fits ? 0 : 1;
    return true;
}

bool ludo_support_list_grow(ludo_compiled *run, uint64_t *cells) {
    support_list *list = ludo_cell_address(cells[0]);
    const uint64_t more = cells[1];
    const item_layout item = {cells[2], cells[3]};
    bool fits = is_granted(run) && more <= UINT64_MAX - list->count;
    if (fits && list->count + more > list->room) {
        const uint64_t needed = list->count + more;
        const uint64_t twice = 2 * list->count;
        fits = take(&run->heap, list, twice > needed ? twice : needed, item, list->block == NULL);
    }
    cells[0] = fits ? 0 : 1;
    return true;
}

/* ---- Finding what is in use --------------------------------------------------------------- */

/* Items that hold Lists themselves, which are still to be looked at. */
typedef struct unseen {
    uint8_t *items;
    uint64_t count;
    const ir_owned *list;
} unseen;

typedef struct walk {
    list_visit *visit;
    void *context;
    ludo_arena arena;
    unseen *items;
    size_t count;
    size_t capacity;
    bool failed;
} walk;

static void visit_list(walk *w, const support_list *list, const ir_owned *of) {
    if (list->items == NULL) {
        return; /* it was never made: top level has not come to it */
    }
    w->failed = !w->visit(w->context, list, of->item_size);
    if (w->failed || of->item == NULL || list->count == 0) {
        return;
    }
    unseen *items = ludo_arena_grow(&w->arena, w->items, w->count, &w->capacity, sizeof *items);
    if (items == NULL) {
        w->failed = true;
        return;
    }
    w->items = items;
    items[w->count++] = (unseen){list->items, list->count, of};
}

static uint32_t tag_at(const uint8_t *at, uint32_t size) {
    uint16_t two = 0;
    uint32_t four = 0;
    memcpy(&two, at, size == sizeof two ? sizeof two : 0);
    memcpy(&four, at, size == sizeof four ? sizeof four : 0);
    return size == 1 ? *at : size == sizeof two ? two : four;
}

/* As deep as the types are written inside each other: a List's items wait. */
static void visit_value(walk *w, uint8_t *at, const ir_owned *of) {
    if (of->kind == IR_OWNED_LIST) {
        visit_list(w, (const support_list *)(const void *)at, of);
        return;
    }
    if (of->kind == IR_OWNED_ARRAY) {
        for (uint64_t i = 0; i < of->count && !w->failed; i++) {
            visit_value(w, at + i * of->item_size, of->item);
        }
        return;
    }
    for (const ir_owned_part *part = of->parts; part != NULL && !w->failed; part = part->next) {
        if (of->tag_size == 0 || tag_at(at, of->tag_size) == part->tag) {
            visit_value(w, at + part->offset, part->of);
        }
    }
}

bool ludo_visit_lists(const build *it, list_visit *visit, void *context) {
    walk w = {.visit = visit, .context = context};
    for (size_t i = 0; i < it->list.global_count && !w.failed; i++) {
        const ir_global *of = &it->list.globals[i];
        if (of->owned != NULL) {
            visit_value(&w,
                        of->at.base == IR_AT_PERSIST ? it->places[of->at.which]
                                                     : it->globals + of->at.offset,
                        of->owned);
        }
    }
    while (w.count != 0 && !w.failed) {
        const unseen next = w.items[--w.count];
        for (uint64_t i = 0; i < next.count && !w.failed; i++) {
            visit_value(&w, next.items + i * next.list->item_size, next.list->item);
        }
    }
    ludo_arena_destroy(&w.arena);
    return !w.failed;
}

static bool reach(void *context, const support_list *list, uint32_t item_size) {
    (void)context;
    (void)item_size;
    if (list->block != NULL) {
        list->block->reached = true;
    }
    return true;
}

/* ---- Giving back -------------------------------------------------------------------------- */

/* With no memory for the walk everything stays, and the next turn's end tries again. */
static void sweep(heap *of, const build *plays) {
    const bool walked = ludo_visit_lists(plays, reach, NULL);
    heap_block **link = &of->blocks;
    of->kept = walked ? 0 : of->kept;
    while (*link != NULL) {
        heap_block *it = *link;
        if (walked && !it->reached) {
            *link = it->next;
            ludo_arena arena = it->arena; /* it is in there itself */
            ludo_arena_retire(&arena, &of->retired);
            continue;
        }
        it->reached = false;
        of->kept += walked ? ludo_arena_size(&it->arena) : 0;
        link = &it->next;
    }
    of->fresh = walked ? 0 : of->fresh;
}

void ludo_heap_end_turn(heap *of, const build *plays, bool always) {
    ludo_arena before = of->retired;
    of->retired = (ludo_arena){0};
    ludo_arena_retire(&of->turn, &of->retired);
    if (always || (of->fresh > WORTH_A_WALK && of->fresh > of->kept)) {
        sweep(of, plays);
    }
    ludo_arena_bury(&before);
}

void ludo_heap_free(heap *of) {
    while (of->blocks != NULL) {
        ludo_arena arena = of->blocks->arena;
        of->blocks = of->blocks->next;
        ludo_arena_destroy(&arena);
    }
    ludo_arena_destroy(&of->turn);
    ludo_arena_destroy(&of->retired);
}

size_t ludo_heap_size(const heap *of) {
    return (size_t)(of->fresh + of->kept) + ludo_arena_size(&of->turn) +
           ludo_arena_size(&of->retired);
}
