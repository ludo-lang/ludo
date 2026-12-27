/* An x86-64 instruction as bytes: prefixes, REX, the opcode, ModRM, SIB and a displacement
   (Intel's manual, volume 2, chapter 2). */
#include "x64.h"

#include <string.h>

void *ludo_x64_grow(x64_generator *g, void *items, size_t count, size_t *capacity, size_t size) {
    void *made = ludo_arena_grow(g->arena, items, count, capacity, size);
    g->failed = g->failed || made == NULL;
    return made;
}

void ludo_x64_byte(x64_generator *g, uint32_t byte) {
    uint8_t *bytes = ludo_x64_grow(g, g->bytes, g->size, &g->capacity, 1);
    if (bytes != NULL) {
        g->bytes = bytes;
        bytes[g->size++] = (uint8_t)(byte & 0xFFu);
    }
}

void ludo_x64_u32(x64_generator *g, uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        ludo_x64_byte(g, value >> shift);
    }
}

void ludo_x64_u64(x64_generator *g, uint64_t value) {
    ludo_x64_u32(g, (uint32_t)(value & UINT32_MAX));
    ludo_x64_u32(g, (uint32_t)(value >> 32));
}

void ludo_x64_op(x64_generator *g, unsigned flags, uint32_t opcode, uint32_t reg, x64_operand rm) {
    enum { REX = 0x40, REX_W = 8, REX_R = 4, REX_B = 1 };
    const uint32_t base = (uint32_t)rm.base;
    const uint32_t rex = ((flags & X64_WIDE) != 0 ? (uint32_t)REX_W : 0u) |
                         (reg > 7 ? (uint32_t)REX_R : 0u) | (base > 7 ? (uint32_t)REX_B : 0u);
    if ((flags & X64_66) != 0) {
        ludo_x64_byte(g, 0x66);
    }
    if ((flags & X64_F2) != 0) {
        ludo_x64_byte(g, 0xF2);
    }
    if ((flags & X64_F3) != 0) {
        ludo_x64_byte(g, 0xF3);
    }
    if (rex != 0) {
        ludo_x64_byte(g, REX | rex);
    }
    if (opcode > 0xFFFF) {
        ludo_x64_byte(g, opcode >> 16);
    }
    if (opcode > 0xFF) {
        ludo_x64_byte(g, opcode >> 8);
    }
    ludo_x64_byte(g, opcode);
    const uint32_t middle = (reg & 7u) << 3;
    if (!rm.in_memory) {
        ludo_x64_byte(g, 0xC0u | middle | (base & 7u));
        return;
    }
    const bool is_short = rm.offset < 128;
    ludo_x64_byte(g, (is_short ? 0x40u : 0x80u) | middle | (base & 7u));
    if ((base & 7u) == X64_RSP) {
        ludo_x64_byte(g, 0x24); /* no index */
    }
    if (is_short) {
        ludo_x64_byte(g, rm.offset);
    } else {
        ludo_x64_u32(g, rm.offset);
    }
}

void ludo_x64_patch(x64_generator *g, size_t at, size_t target) {
    if (g->failed) {
        return;
    }
    const uint32_t distance = (uint32_t)((uint64_t)target - (uint64_t)(at + 4));
    for (size_t i = 0; i < 4; i++) {
        g->bytes[at + i] = (uint8_t)((distance >> (8 * i)) & 0xFFu);
    }
}
