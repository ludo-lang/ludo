/* The one heap-owning component. Every allocation belongs to an arena and
   dies wholesale; returned addresses have max_align_t alignment. */
#include "ludo_arena.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct ludo_arena_block {
    struct ludo_arena_block *next;
    size_t used;
    size_t capacity;
    max_align_t data[];
};

void *ludo_arena_alloc(ludo_arena *arena, size_t size) {
    const size_t alignment = _Alignof(max_align_t);
    if (size > SIZE_MAX - (alignment - 1)) {
        return NULL;
    }
    size_t aligned = (size + alignment - 1) / alignment * alignment;
    ludo_arena_block *block = arena->head;
    if (block == NULL || aligned > block->capacity - block->used) {
        size_t capacity = aligned > 8192 ? aligned : 8192;
        if (capacity > SIZE_MAX - sizeof *block) {
            return NULL;
        }
        block = malloc(sizeof *block + capacity); /* ludo-allow-malloc */
        if (block == NULL) {
            return NULL;
        }
        block->next = arena->head;
        block->used = 0;
        block->capacity = capacity;
        arena->head = block;
    }
    void *result = (unsigned char *)block->data + block->used;
    block->used += aligned;
    return result;
}

void *ludo_arena_grow(ludo_arena *arena, void *items, size_t count, size_t *capacity, size_t size) {
    if (count < *capacity) {
        return items;
    }
    size_t wider = *capacity == 0 ? 16 : *capacity * 2;
    if (wider < *capacity || wider > SIZE_MAX / size) {
        return NULL;
    }
    void *fresh = ludo_arena_alloc(arena, wider * size);
    if (fresh == NULL) {
        return NULL;
    }
    if (count != 0) {
        memcpy(fresh, items, count * size);
    }
    *capacity = wider;
    return fresh;
}

void *ludo_arena_widen(ludo_arena *arena, void *bytes, size_t count, size_t more,
                       size_t *capacity) {
    if (more <= *capacity - count) {
        return bytes;
    }
    if (more > SIZE_MAX / 2 - count) {
        return NULL;
    }
    const size_t wider = (count + more) * 2;
    void *fresh = ludo_arena_alloc(arena, wider);
    if (fresh == NULL) {
        return NULL;
    }
    if (count != 0) {
        memcpy(fresh, bytes, count);
    }
    *capacity = wider;
    return fresh;
}

char *ludo_arena_text(ludo_arena *arena, const char *text, size_t length) {
    char *made = ludo_arena_alloc(arena, length + 1);
    if (made != NULL) {
        if (length != 0) {
            memcpy(made, text, length);
        }
        made[length] = '\0';
    }
    return made;
}

void ludo_arena_destroy(ludo_arena *arena) {
    ludo_arena_block *block = arena->head;
    while (block != NULL) {
        ludo_arena_block *next = block->next;
        free(block); /* ludo-allow-malloc */
        block = next;
    }
    arena->head = NULL;
}

void ludo_arena_retire(ludo_arena *arena, ludo_arena *retired) {
#ifdef LUDO_ARENA_POISON
    while (arena->head != NULL) {
        ludo_arena_block *block = arena->head;
        memset(block->data, LUDO_ARENA_DEAD, block->capacity);
        arena->head = block->next;
        block->next = retired->head;
        retired->head = block;
    }
#else
    (void)retired;
    ludo_arena_destroy(arena);
#endif
}

void ludo_arena_bury(ludo_arena *retired) {
#ifdef LUDO_ARENA_POISON
    for (const ludo_arena_block *block = retired->head; block != NULL; block = block->next) {
        const unsigned char *bytes = (const unsigned char *)block->data;
        for (size_t i = 0; i < block->capacity; i++) {
            if (bytes[i] != LUDO_ARENA_DEAD) {
                abort(); /* something wrote through a pointer into reclaimed memory */
            }
        }
    }
#endif
    ludo_arena_destroy(retired);
}

size_t ludo_arena_size(const ludo_arena *arena) {
    size_t size = 0;
    for (const ludo_arena_block *block = arena->head; block != NULL; block = block->next) {
        size += block->capacity;
    }
    return size;
}
