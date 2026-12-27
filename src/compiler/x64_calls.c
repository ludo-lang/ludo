/* Calls of functions and of the support code, and the way in from C and out to it. This file is
   what a system with another C calling convention changes. */
#include "run.h"

/* What a program may use of the stack below where it is entered. It leaves the support code and
   the host the rest of the 8 MiB that Linux gives. */
enum { STACK = 4 * 1024 * 1024 };

static x64_operand context(size_t offset) { return ludo_x64_at(X64_R15, (uint32_t)offset); }

void ludo_x64_parameter(x64_generator *g, const ir_instruction *it) {
    ludo_x64_op(g, X64_WIDE, 0x8B, X64_RAX, ludo_x64_at(X64_RBP, 16 + 8 * (uint32_t)it->bits));
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

static void pass_arguments(x64_generator *g, const ir_instruction *it) {
    for (size_t i = 0; i < it->arg_count; i++) {
        ludo_x64_load_temp(g, X64_RAX, it->args[i]);
        ludo_x64_op(g, X64_WIDE, 0x89, X64_RAX, ludo_x64_at(X64_RSP, 8 * (uint32_t)i));
    }
}

void ludo_x64_call(x64_generator *g, const ir_instruction *it) {
    pass_arguments(g, it);
    ludo_x64_byte(g, 0xE8); /* call rel32 */
    x64_patch *calls = ludo_x64_grow(g, g->calls, g->call_count, &g->call_capacity, sizeof *calls);
    x64_site *sites = ludo_x64_grow(g, g->sites, g->site_count, &g->site_capacity, sizeof *sites);
    if (calls == NULL || sites == NULL) {
        return;
    }
    g->calls = calls;
    g->sites = sites;
    calls[g->call_count++] = (x64_patch){.at = g->size, .target = (size_t)it->bits};
    ludo_x64_u32(g, 0);
    sites[g->site_count++] = (x64_site){
        .offset = g->size, .call = it->node, .callee = g->program->functions[it->bits]->decl};
    if (it->to != 0) {
        ludo_x64_store_temp(g, it->to, X64_RAX);
    }
}

/* function(run, cells) */
void ludo_x64_call_support(x64_generator *g, size_t which) {
    const size_t function = which * sizeof(support_row) + offsetof(support_row, function);
    ludo_x64_op(g, X64_WIDE, 0x89, X64_R15, ludo_x64_reg(X64_RDI)); /* mov rdi, r15 */
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RSP, ludo_x64_reg(X64_RSI)); /* mov rsi, rsp */
    ludo_x64_op(g, X64_WIDE, 0x8B, X64_RAX, context(offsetof(machine_context, support)));
    ludo_x64_op(g, 0, 0xFF, 2, ludo_x64_at(X64_RAX, (uint32_t)function)); /* call [rax+...] */
    ludo_x64_op(g, 0, 0x84, X64_RAX, ludo_x64_reg(X64_RAX));              /* test al, al */
    ludo_x64_byte(g, 0x0F);                                               /* jz stop */
    ludo_x64_byte(g, 0x84);
    ludo_x64_u32(g, 0);
    ludo_x64_patch(g, g->size - 4, g->stop);
}

void ludo_x64_support(x64_generator *g, const ir_instruction *it) {
    pass_arguments(g, it);
    ludo_x64_call_support(g, (size_t)it->bits);
    if (it->to != 0) {
        ludo_x64_read(g, it->type, ludo_x64_at(X64_RSP, 0));
        ludo_x64_store_temp(g, it->to, X64_RAX);
    }
}

/* enter(run, function): 1 when the function returned, and 0 when the run was stopped, from
   however deep. Nothing is unwound: the frames are left as they are, C is told where they begin,
   and then the stack is put back to where it was (ch5 6.2). */
void ludo_x64_entry(x64_generator *g, x64_program *out) {
    enum { PUSH = 0x50, POP = 0x58 };
    const x64_operand entry_stack = context(offsetof(machine_context, entry_stack));
    /* A sanitizer reads the 8 bytes before a function that C calls through a pointer. */
    for (int i = 0; i < 16; i++) {
        ludo_x64_byte(g, 0xCC);
    }
    out->enter = g->size;
    ludo_x64_byte(g, PUSH + X64_RBP);
    ludo_x64_byte(g, 0x41); /* push r15 */
    ludo_x64_byte(g, PUSH + (X64_R15 & 7));
    ludo_x64_op(g, X64_WIDE, 0x83, 5, ludo_x64_reg(X64_RSP)); /* sub rsp, 8: a multiple of 16 */
    ludo_x64_byte(g, 8);
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RDI, ludo_x64_reg(X64_R15)); /* mov r15, rdi */
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RSP, entry_stack);
    /* lea rax, [rsp - STACK]: here, as C cannot say where its stack is. */
    ludo_x64_op(g, X64_WIDE, 0x8D, X64_RAX, ludo_x64_at(X64_RSP, 0u - (uint32_t)STACK));
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RAX, context(offsetof(machine_context, stack_end)));
    ludo_x64_op(g, 0, 0x31, X64_RBP, ludo_x64_reg(X64_RBP)); /* xor ebp, ebp */
    ludo_x64_op(g, 0, 0xFF, 2, ludo_x64_reg(X64_RSI));       /* call rsi */
    ludo_x64_byte(g, 0xB8);                                  /* mov eax, 1 */
    ludo_x64_u32(g, 1);
    const size_t leave = g->size;
    ludo_x64_op(g, X64_WIDE, 0x83, 0, ludo_x64_reg(X64_RSP)); /* add rsp, 8 */
    ludo_x64_byte(g, 8);
    ludo_x64_byte(g, 0x41);
    ludo_x64_byte(g, POP + (X64_R15 & 7));
    ludo_x64_byte(g, POP + X64_RBP);
    ludo_x64_byte(g, 0xC3); /* ret */

    g->exhausted = g->size;
    ludo_x64_op(g, 0, 0x31, X64_RBP, ludo_x64_reg(X64_RBP)); /* no frame to tell of */
    g->stop = g->size;
    ludo_x64_op(g, X64_WIDE, 0x89, X64_R15, ludo_x64_reg(X64_RDI)); /* stopped(run, rbp) */
    ludo_x64_op(g, X64_WIDE, 0x89, X64_RBP, ludo_x64_reg(X64_RSI));
    ludo_x64_op(g, 0, 0xFF, 2, context(offsetof(machine_context, stopped)));
    ludo_x64_op(g, X64_WIDE, 0x8B, X64_RSP, entry_stack);
    ludo_x64_op(g, 0, 0x31, X64_RAX, ludo_x64_reg(X64_RAX));
    ludo_x64_byte(g, 0xE9); /* jmp leave */
    ludo_x64_u32(g, 0);
    ludo_x64_patch(g, g->size - 4, leave);
}
