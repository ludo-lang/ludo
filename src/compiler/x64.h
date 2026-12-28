/* The x86-64 generator: translates the instruction list, one instruction at a time and without
   optimising. It is plain C over a buffer, so it works on every host; code_memory.c is what
   makes the bytes run.

     x64.c          the program: functions, labels, the dispatch
     x64_frames.c   entering and leaving a function, and where its temps and slots are
     x64_encode.c   how an x86-64 instruction is written as bytes
     x64_memory.c   constants, loads, stores and copies
     x64_numbers.c  arithmetic, casts and comparison
     x64_calls.c    calls of functions and of the support code

   How the code uses the machine:

     r15            the ludo_compiled, from entry to return. Everything outside the frame is
                    reached through it
     rbp            the frame's end. [rbp] is the caller's rbp and [rbp+8] the return address:
                    the chain a fault report walks. The outermost function finds a 0 in [rbp]
     rsp            the frame's start, fixed for the whole body
     rax rcx rdx rsi rdi xmm0 xmm1
                    free within one instruction, and hold nothing from one to the next

     [rbp+16+8*i]   the function's argument i
     [rsp+8*i]      argument i of a call it makes, and then a support function's result
     above those    its temps, a cell of 8 bytes each, and then its slots. In a function that
                    has too much for the stack a large slot is in a room of the run's (rooms.h),
                    and has a cell here with its address

   A cell holds an integer extended to 64 bits as its type's sign says, a bool as 0 or 1, and
   an f32 in its low half, with anything above. A result comes back in rax as a cell, a float
   too. Only entry, the stop and x64_calls.c know the C calling convention of the system.

   Private to src/compiler/. */
#ifndef LUDO_X64_H
#define LUDO_X64_H

#include "ir.h"

typedef enum x64_register {
    X64_RAX,
    X64_RCX,
    X64_RDX,
    X64_RBX,
    X64_RSP,
    X64_RBP,
    X64_RSI,
    X64_RDI,
    X64_R15 = 15
} x64_register;

/* A register, or memory at one. An SSE register is its number, in either place. */
typedef struct x64_operand {
    bool in_memory;
    x64_register base;
    uint32_t offset;
} x64_operand;

/* Where a call returns to, and which call that is: a fault report's chain. */
typedef struct x64_site {
    size_t offset; /* in the code */
    ludo_node_id call;
    ludo_node_id callee;  /* or 0, when the caller's frame has the callee's address in a cell: */
    uint32_t callee_cell; /* where, from its rsp */
} x64_site;

/* Where an instruction's code begins, for the printed form. */
typedef struct x64_mark {
    size_t offset;
    size_t function;
    size_t instruction;
} x64_mark;

typedef struct x64_program {
    const uint8_t *bytes;
    size_t size;
    size_t enter;            /* the code that C calls: enter(run, function) */
    const size_t *functions; /* each one's offset, by its index in the list */
    const x64_site *sites;   /* by offset */
    size_t site_count;
    const x64_mark *marks; /* by offset */
    size_t mark_count;
} x64_program;

/* What C calls to run a function of no arguments. False when it was stopped. */
typedef uint32_t x64_enter(void *run, const void *function);

/* False when there is no memory. */
bool ludo_x64_generate(const ir_program *program, ludo_arena *arena, x64_program *out);

/* ---- Among the x64*.c files ------------------------------------------------------------- */

/* A jump whose distance is not known yet: 4 bytes that end at `at` + 4. */
typedef struct x64_patch {
    size_t at;
    size_t target; /* a label of the function, or a function's index */
} x64_patch;

typedef struct x64_generator {
    const ir_program *program;
    ludo_arena *arena;
    uint8_t *bytes;
    size_t size;
    size_t capacity;
    bool failed; /* no memory; nothing more is written */

    const ir_function *function;
    uint32_t temps; /* where in the frame they begin */
    uint32_t *slots;
    bool *is_away;  /* by slot: it is not in the frame, but a cell with its address is */
    bool has_room;  /* the function took one, so that it gives one back */
    size_t *labels; /* by label: its offset */
    x64_patch *jumps;
    size_t jump_count;
    size_t jump_capacity;

    x64_patch *calls;
    size_t call_count;
    size_t call_capacity;
    x64_site *sites;
    size_t site_count;
    size_t site_capacity;
    x64_mark *marks;
    size_t mark_count;
    size_t mark_capacity;
    size_t stop;      /* the shared code that ends the run */
    size_t exhausted; /* the same, for a function that has no memory to start with */
} x64_generator;

void *ludo_x64_grow(x64_generator *g, void *items, size_t count, size_t *capacity, size_t size);

/* x64_encode.c. An opcode is up to three bytes, the first highest: 0x0FAF is 0F AF. */
enum {
    X64_WIDE = 1, /* 64 bits */
    X64_66 = 2,   /* prefixes, which with an SSE opcode choose the operation */
    X64_F2 = 4,
    X64_F3 = 8
};
void ludo_x64_byte(x64_generator *g, uint32_t byte);
void ludo_x64_u32(x64_generator *g, uint32_t value);
void ludo_x64_u64(x64_generator *g, uint64_t value);
/* reg is the register operand, or the digit of an opcode that has one. */
void ludo_x64_op(x64_generator *g, unsigned flags, uint32_t opcode, uint32_t reg, x64_operand rm);
/* The 4 bytes after an opcode that jumps or calls. */
void ludo_x64_patch(x64_generator *g, size_t at, size_t target);

static inline x64_operand ludo_x64_at(x64_register base, uint32_t offset) {
    return (x64_operand){.in_memory = true, .base = base, .offset = offset};
}

static inline x64_operand ludo_x64_reg(uint32_t reg) {
    return (x64_operand){.base = (x64_register)reg};
}

/* x64_frames.c */
void ludo_x64_begin(x64_generator *g);
/* An IR_RETURN. */
void ludo_x64_end(x64_generator *g, const ir_instruction *it);

/* x64_memory.c */
x64_operand ludo_x64_temp(const x64_generator *g, ir_temp temp);
void ludo_x64_load_temp(x64_generator *g, x64_register to, ir_temp temp);
void ludo_x64_store_temp(x64_generator *g, ir_temp temp, x64_register from);
/* The operand for an address. It may use scratch, which it then holds until it is used. */
x64_operand ludo_x64_address(x64_generator *g, ir_address at, x64_register scratch);
void ludo_x64_const(x64_generator *g, const ir_instruction *it);
void ludo_x64_load(x64_generator *g, const ir_instruction *it);
void ludo_x64_store(x64_generator *g, const ir_instruction *it);
void ludo_x64_address_of(x64_generator *g, const ir_instruction *it);
void ludo_x64_element(x64_generator *g, const ir_instruction *it);
void ludo_x64_copy_bytes(x64_generator *g, const ir_instruction *it);
/* A value of the type from memory to rax, as a cell. */
void ludo_x64_read(x64_generator *g, ir_type type, x64_operand from);

/* x64_numbers.c */
void ludo_x64_arithmetic(x64_generator *g, const ir_instruction *it);
void ludo_x64_divide(x64_generator *g, const ir_instruction *it);
void ludo_x64_bits(x64_generator *g, const ir_instruction *it);
void ludo_x64_shift(x64_generator *g, const ir_instruction *it);
void ludo_x64_negate(x64_generator *g, const ir_instruction *it);
void ludo_x64_cast(x64_generator *g, const ir_instruction *it);
void ludo_x64_not(x64_generator *g, const ir_instruction *it);
void ludo_x64_compare(x64_generator *g, const ir_instruction *it);

/* x64_calls.c */
void ludo_x64_call(x64_generator *g, const ir_instruction *it);
void ludo_x64_call_at(x64_generator *g, const ir_instruction *it);
void ludo_x64_function(x64_generator *g, const ir_instruction *it);
void ludo_x64_support(x64_generator *g, const ir_instruction *it);
/* The call itself: the arguments are in place, and the result will be. */
void ludo_x64_call_support(x64_generator *g, size_t which);
void ludo_x64_parameter(x64_generator *g, const ir_instruction *it);
/* The code that C enters through, and the code that ends a run. */
void ludo_x64_entry(x64_generator *g, x64_program *out);

/* x64.c: a jump to one of the function's labels. The opcode is a jump's with 4 bytes after it. */
void ludo_x64_jump(x64_generator *g, uint32_t opcode, ir_label label);

#endif
