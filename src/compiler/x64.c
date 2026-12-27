#include "run.h"

enum { JUMP = 0xE9, JUMP_BELOW = 0x0F82, JUMP_ZERO = 0x0F84, JUMP_NOT_ZERO = 0x0F85 };

void ludo_x64_jump(x64_generator *g, uint32_t opcode, ir_label label) {
    if (opcode > 0xFF) {
        ludo_x64_byte(g, opcode >> 8);
    }
    ludo_x64_byte(g, opcode);
    x64_patch *jumps = ludo_x64_grow(g, g->jumps, g->jump_count, &g->jump_capacity, sizeof *jumps);
    if (jumps == NULL) {
        return;
    }
    g->jumps = jumps;
    jumps[g->jump_count++] = (x64_patch){.at = g->size, .target = label};
    ludo_x64_u32(g, 0);
}

static void jump_on(x64_generator *g, const ir_instruction *it) {
    ludo_x64_op(g, 0, 0x80, 7, ludo_x64_temp(g, it->a)); /* cmp byte [a], 0 */
    ludo_x64_byte(g, 0);
    ludo_x64_jump(g, it->op == IR_JUMP_IF ? JUMP_NOT_ZERO : JUMP_ZERO, it->label);
}

/* ---- Frames ----------------------------------------------------------------------------- */

static uint32_t rounded(uint32_t size, uint32_t align) {
    return (size + align - 1) / align * align;
}

/* Gives the temps and the slots their places. The frame's size, and the largest alignment. */
static uint32_t lay_out(x64_generator *g, uint32_t *align) {
    const ir_function *fn = g->function;
    size_t cells = 1; /* a support function's result */
    for (size_t i = 0; i < fn->instruction_count; i++) {
        const size_t passed = fn->instructions[i].arg_count;
        cells = passed > cells ? passed : cells;
    }
    g->temps = (uint32_t)(8 * cells);
    uint32_t size = g->temps + (uint32_t)(8 * fn->temp_count);
    *align = 16;
    for (size_t i = 0; i < fn->slot_count; i++) {
        size = rounded(size, fn->slots[i].align);
        g->slots[i] = size;
        size += fn->slots[i].size;
        *align = fn->slots[i].align > *align ? fn->slots[i].align : *align;
    }
    return rounded(size, *align);
}

static void begin_function(x64_generator *g) {
    uint32_t align = 0;
    const uint32_t size = lay_out(g, &align);
    ludo_x64_byte(g, 0x55); /* push rbp */
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RSP, ludo_x64_reg(X64_RBP));
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RSP, ludo_x64_reg(X64_RAX)); /* mov rax, rsp */
    ludo_x64_op(g, X64_WIDE, 0x81, 5, ludo_x64_reg(X64_RAX));       /* sub rax, size */
    ludo_x64_u32(g, size);
    ludo_x64_op(g, X64_WIDE, 0x3B, X64_RAX, /* cmp rax, the end */
                ludo_x64_at(X64_R15, (uint32_t)offsetof(machine_context, stack_end)));
    ludo_x64_byte(g, 0x0F);
    ludo_x64_byte(g, 0x82); /* jb */
    ludo_x64_u32(g, 0);
    ludo_x64_patch(g, g->size - 4, g->exhausted);
    if (align > 16) {
        ludo_x64_op(g, X64_WIDE, 0x81, 4, ludo_x64_reg(X64_RAX)); /* and rax, -align */
        ludo_x64_u32(g, 0u - align);
    }
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RAX, ludo_x64_reg(X64_RSP)); /* mov rsp, rax */
}

static void end_function(x64_generator *g, const ir_instruction *it) {
    if (it->a != 0) {
        ludo_x64_load_temp(g, X64_RAX, it->a);
    }
    ludo_x64_byte(g, 0xC9); /* leave */
    ludo_x64_byte(g, 0xC3); /* ret */
}

/* ---- The dispatch ----------------------------------------------------------------------- */

static void translate(x64_generator *g, const ir_instruction *it) {
    switch (it->op) {
    case IR_CONST:
        ludo_x64_const(g, it);
        return;
    case IR_COPY:
        ludo_x64_load_temp(g, X64_RAX, it->a);
        ludo_x64_store_temp(g, it->to, X64_RAX);
        return;
    case IR_PARAMETER:
        ludo_x64_parameter(g, it);
        return;
    case IR_LOAD:
        ludo_x64_load(g, it);
        return;
    case IR_STORE:
        ludo_x64_store(g, it);
        return;
    case IR_ADDRESS_OF:
        ludo_x64_address_of(g, it);
        return;
    case IR_COPY_BYTES:
        ludo_x64_copy_bytes(g, it);
        return;
    case IR_ADD:
    case IR_SUBTRACT:
    case IR_MULTIPLY:
        ludo_x64_arithmetic(g, it);
        return;
    case IR_DIVIDE:
    case IR_REMAINDER:
        ludo_x64_divide(g, it);
        return;
    case IR_AND:
    case IR_OR:
    case IR_XOR:
        ludo_x64_bits(g, it);
        return;
    case IR_SHIFT_LEFT:
    case IR_SHIFT_RIGHT:
        ludo_x64_shift(g, it);
        return;
    case IR_NEGATE:
        ludo_x64_negate(g, it);
        return;
    case IR_CAST:
        ludo_x64_cast(g, it);
        return;
    case IR_NOT:
        ludo_x64_not(g, it);
        return;
    case IR_COMPARE:
        ludo_x64_compare(g, it);
        return;
    case IR_LABEL:
        g->labels[it->label] = g->size;
        return;
    case IR_JUMP:
        ludo_x64_jump(g, JUMP, it->label);
        return;
    case IR_JUMP_IF:
    case IR_JUMP_UNLESS:
        jump_on(g, it);
        return;
    case IR_CALL:
        ludo_x64_call(g, it);
        return;
    case IR_SUPPORT:
        ludo_x64_support(g, it);
        return;
    case IR_RETURN:
        end_function(g, it);
        return;
    }
}

static void mark(x64_generator *g, size_t function, size_t instruction) {
    x64_mark *marks = ludo_x64_grow(g, g->marks, g->mark_count, &g->mark_capacity, sizeof *marks);
    if (marks != NULL) {
        g->marks = marks;
        marks[g->mark_count++] =
            (x64_mark){.offset = g->size, .function = function, .instruction = instruction};
    }
}

static void generate_function(x64_generator *g, size_t index) {
    const ir_function *fn = g->program->functions[index];
    ludo_arena scratch = {0}; /* for what only this function needs */
    g->function = fn;
    g->jump_count = 0;
    g->slots = ludo_arena_alloc(&scratch, (fn->slot_count + 1) * sizeof *g->slots);
    g->labels = ludo_arena_alloc(&scratch, ((size_t)fn->label_count + 1) * sizeof *g->labels);
    g->failed = g->failed || g->slots == NULL || g->labels == NULL;
    if (!g->failed) {
        begin_function(g);
        for (size_t i = 0; i < fn->instruction_count && !g->failed; i++) {
            mark(g, index, i);
            translate(g, &fn->instructions[i]);
        }
        for (size_t i = 0; i < g->jump_count; i++) {
            ludo_x64_patch(g, g->jumps[i].at, g->labels[g->jumps[i].target]);
        }
    }
    ludo_arena_destroy(&scratch);
}

bool ludo_x64_generate(const ir_program *program, ludo_arena *arena, x64_program *out) {
    x64_generator g = {.program = program, .arena = arena};
    size_t *functions = ludo_arena_alloc(arena, (program->function_count + 1) * sizeof *functions);
    *out = (x64_program){0};
    if (functions == NULL) {
        return false;
    }
    ludo_x64_entry(&g, out);
    for (size_t i = 0; i < program->function_count; i++) {
        functions[i] = g.size;
        generate_function(&g, i);
    }
    for (size_t i = 0; i < g.call_count; i++) {
        ludo_x64_patch(&g, g.calls[i].at, functions[g.calls[i].target]);
    }
    out->bytes = g.bytes;
    out->size = g.size;
    out->functions = functions;
    out->sites = g.sites;
    out->site_count = g.site_count;
    out->marks = g.marks;
    out->mark_count = g.mark_count;
    return !g.failed;
}
