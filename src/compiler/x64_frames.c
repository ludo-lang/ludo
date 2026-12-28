/* Entering and leaving a function, and where its temps and slots are. */
#include "run.h"

/* A frame of FRAME_MAX and less has all its slots in it. A larger one keeps only those of
   SLOT_MAX and less, so a deep call with a large value takes little of the stack. No frame is
   aligned to more than ALIGN_MAX, which is a page. */
enum { FRAME_MAX = 64 * 1024, SLOT_MAX = 1024, ALIGN_MAX = 4096 };

typedef struct sizes {
    uint32_t frame;
    uint32_t frame_align;
    uint64_t room; /* for the slots that are away, or 0 */
    uint32_t room_align;
} sizes;

static void choose(x64_generator *g) {
    const ir_function *fn = g->function;
    uint64_t total = 0;
    for (size_t i = 0; i < fn->slot_count; i++) {
        total += fn->slots[i].size;
    }
    for (size_t i = 0; i < fn->slot_count; i++) {
        g->is_away[i] =
            (total > FRAME_MAX && fn->slots[i].size > SLOT_MAX) || fn->slots[i].align > ALIGN_MAX;
    }
}

/* Gives the temps and the slots their places. */
static sizes lay_out(x64_generator *g) {
    const ir_function *fn = g->function;
    sizes made = {.frame_align = 16, .room_align = 1};
    size_t cells = 2; /* what taking a room is given, and a support function's result */
    for (size_t i = 0; i < fn->instruction_count; i++) {
        const size_t passed = fn->instructions[i].arg_count;
        cells = passed > cells ? passed : cells;
    }
    choose(g);
    g->temps = (uint32_t)(8 * cells);
    uint64_t size = g->temps + 8 * (uint64_t)fn->temp_count;
    for (size_t i = 0; i < fn->slot_count; i++) {
        ir_slot in_frame = fn->slots[i];
        if (g->is_away[i]) {
            made.room = ludo_ir_rounded(made.room, in_frame.align) + in_frame.size;
            made.room_align = in_frame.align > made.room_align ? in_frame.align : made.room_align;
            in_frame = (ir_slot){.size = 8, .align = 8};
        }
        size = ludo_ir_rounded(size, in_frame.align);
        g->slots[i] = (uint32_t)size;
        size += in_frame.size;
        made.frame_align = in_frame.align > made.frame_align ? in_frame.align : made.frame_align;
    }
    made.frame = (uint32_t)ludo_ir_rounded(size, made.frame_align);
    return made;
}

/* Takes a room, and leaves the address of each slot in it in the slot's cell. */
static void take_room(x64_generator *g, const sizes *of) {
    const ir_function *fn = g->function;
    const uint64_t arguments[] = {of->room, of->room_align};
    for (uint32_t i = 0; i < 2; i++) {
        ludo_x64_byte(g, 0x48); /* mov rax, imm64 */
        ludo_x64_byte(g, 0xB8);
        ludo_x64_u64(g, arguments[i]);
        ludo_x64_op(g, X64_WIDE, 0x89, X64_RAX, ludo_x64_at(X64_RSP, 8 * i));
    }
    ludo_x64_call_support(g, SUPPORT_TAKE_ROOM);
    ludo_x64_patch(g, g->size - 4, g->exhausted); /* and not to where a run is stopped */
    uint64_t offset = 0;
    for (size_t i = 0; i < fn->slot_count; i++) {
        if (!g->is_away[i]) {
            continue;
        }
        offset = ludo_ir_rounded(offset, fn->slots[i].align);
        /* No room is of 2^31 bytes, so where this does not fit the call did not come back. */
        ludo_x64_op(g, X64_WIDE, 0x8B, X64_RAX, ludo_x64_at(X64_RSP, 0));
        ludo_x64_op(g, X64_WIDE, 0x81, 0, ludo_x64_reg(X64_RAX)); /* add rax, offset */
        ludo_x64_u32(g, (uint32_t)(offset & INT32_MAX));
        ludo_x64_op(g, X64_WIDE, 0x89, X64_RAX, ludo_x64_at(X64_RSP, g->slots[i]));
        offset += fn->slots[i].size;
    }
}

void ludo_x64_begin(x64_generator *g) {
    const sizes of = lay_out(g);
    ludo_x64_byte(g, 0x55); /* push rbp */
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RSP, ludo_x64_reg(X64_RBP));
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RSP, ludo_x64_reg(X64_RAX)); /* mov rax, rsp */
    ludo_x64_op(g, X64_WIDE, 0x81, 5, ludo_x64_reg(X64_RAX));       /* sub rax, size */
    ludo_x64_u32(g, of.frame);
    if (of.frame_align > 16) {
        ludo_x64_op(g, X64_WIDE, 0x81, 4, ludo_x64_reg(X64_RAX)); /* and rax, -align */
        ludo_x64_u32(g, 0u - of.frame_align);
    }
    ludo_x64_op(g, X64_WIDE, 0x3B, X64_RAX, /* cmp rax, the end */
                ludo_x64_at(X64_R15, (uint32_t)offsetof(machine_context, stack_end)));
    ludo_x64_byte(g, 0x0F);
    ludo_x64_byte(g, 0x82); /* jb */
    ludo_x64_u32(g, 0);
    ludo_x64_patch(g, g->size - 4, g->exhausted);
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RAX, ludo_x64_reg(X64_RSP)); /* mov rsp, rax */
    g->has_room = of.room != 0;
    if (g->has_room) {
        take_room(g, &of);
    }
}

void ludo_x64_end(x64_generator *g, const ir_instruction *it) {
    if (g->has_room) {
        ludo_x64_call_support(g, SUPPORT_GIVE_ROOM);
    }
    if (it->a != 0) {
        ludo_x64_load_temp(g, X64_RAX, it->a);
    }
    ludo_x64_byte(g, 0xC9); /* leave */
    ludo_x64_byte(g, 0xC3); /* ret */
}
