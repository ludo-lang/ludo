#include "run.h"

/* So that a recursion without an end stops before the system has no memory left. */
#define ROOMS_MAX ((uint64_t)1 << 30u)

static void empty(rooms *all, room *it) {
    ludo_arena_destroy(&it->arena);
    all->total -= it->size;
    *it = (room){0};
}

void ludo_rooms_free(rooms *it) {
    for (size_t i = 0; i < it->count; i++) {
        empty(it, &it->items[i]);
    }
    ludo_arena_destroy(&it->arena);
    *it = (rooms){0};
}

/* The room at the depth where the calls are, with this much in it, or NULL. */
static room *find(rooms *all, uint64_t size) {
    if (all->used == all->count) {
        room *items =
            ludo_arena_grow(&all->arena, all->items, all->count, &all->capacity, sizeof *items);
        if (items == NULL) {
            return NULL;
        }
        all->items = items;
        items[all->count++] = (room){0};
    }
    room *it = &all->items[all->used];
    if (it->size >= size) {
        return it;
    }
    empty(all, it);
    for (size_t i = all->count; size > ROOMS_MAX - all->total && i > all->used; i--) {
        empty(all, &all->items[i - 1]); /* a deeper call had it, and is over */
    }
    if (size > ROOMS_MAX - all->total) {
        return NULL;
    }
    it->bytes = ludo_arena_alloc(&it->arena, (size_t)size);
    if (it->bytes == NULL) {
        return NULL;
    }
    it->size = size;
    all->total += size;
    return it;
}

bool ludo_support_take_room(ludo_compiled *run, uint64_t *cells) {
    const uint64_t align = cells[1];
    room *it = find(&run->rooms, cells[0] + align);
    if (it == NULL) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
        return false;
    }
    run->rooms.used++;
    const uint64_t at = (uint64_t)(uintptr_t)it->bytes;
    cells[0] = (at + align - 1) / align * align;
    return true;
}

bool ludo_support_give_room(ludo_compiled *run, uint64_t *cells) {
    (void)cells;
    run->rooms.used--;
    return true;
}
