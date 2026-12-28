/* The instruction list (ADR-0071): what lies between the checked program and a generator.
   Its values are typed, its generics are expanded, and every check and jump is an
   instruction. The rules of the language are all in it, so that a target only translates.
   It is not SSA: IR_COPY may give a temp another value.

   A function computes in temps, each one scalar, and keeps what has a place in memory: the
   program's bindings and every aggregate are in slots of the frame, or behind an address.
   lower*.c makes the list, print.c prints it, and x64*.c translates it.
   Private to src/compiler/. */
#ifndef LUDO_IR_H
#define LUDO_IR_H

#include "interp/fault.h"
#include "ludo_arena.h"
#include "ludo_frontend.h"

typedef enum ir_type {
    IR_NONE,
    IR_BOOL, /* one byte in memory, 0 or 1 */
    IR_I8,
    IR_I16,
    IR_I32,
    IR_I64,
    IR_U8,
    IR_U16,
    IR_U32,
    IR_U64,
    IR_F32,
    IR_F64,
    IR_ADDRESS
} ir_type;

typedef uint32_t ir_temp;  /* from 1; 0 is none */
typedef uint32_t ir_label; /* from 1, a function's own; 0 is none */

typedef enum ir_base {
    IR_AT_NOTHING,
    IR_AT_SLOT,    /* which: a slot of this frame */
    IR_AT_TEMP,    /* which: a temp that holds an address */
    IR_AT_PERSIST, /* which: a `persist` value of the run's, which outlives the build (ch5 5.2) */
    IR_AT_GLOBAL,  /* the build's constants and top-level bindings */
    IR_AT_LITERAL  /* the build's bytes of text, which nothing writes (ch5 4.5.9) */
} ir_base;

typedef struct ir_address {
    ir_base base;
    uint32_t which;
    uint32_t offset;
} ir_address;

typedef enum ir_op {
    IR_CONST,     /* to = bits, extended to 64 as the type's sign says; a float's own bits */
    IR_COPY,      /* to = a */
    IR_PARAMETER, /* to = the argument at index bits */
    IR_LOAD,      /* to = what is at `at` */
    IR_STORE,     /* at `at`, a */
    IR_ADDRESS_OF,
    IR_FUNCTION,   /* to = the address of the function at index bits, which is good for one build */
    IR_ELEMENT,    /* to = the address `at` + b * bits, b a u64 and bits below 2^31 */
    IR_COPY_BYTES, /* bits bytes, from `from` to `at`; the same place, or two that do not overlap */
    /* On an integer, ADD to DIVIDE go to label when the result does not fit the
       type, and to has then no meaning. On a float label is 0, and on an integer it is where the
       lowering knows that the result fits. */
    IR_ADD,
    IR_SUBTRACT,
    IR_MULTIPLY,
    IR_DIVIDE,    /* an integer b is not 0: a jump before it saw to that */
    IR_REMAINDER, /* the same. It always fits. It and all to SHIFT_RIGHT are on integers only */
    IR_AND,
    IR_OR,
    IR_XOR,
    /* To label when b is below 0, or not below the type's width. The bits that a shift to the left
       pushes out are gone (ch2 8.3.1). */
    IR_SHIFT_LEFT,
    IR_SHIFT_RIGHT,
    IR_NEGATE, /* floats: the sign bit, a NaN's too */
    IR_CAST, /* to, of the type, = a, of its temp's type (ch2 2.9). Not from a float to an integer,
                nor from a u64 to a float: SUPPORT_CAST does those */
    IR_NOT,
    IR_COMPARE, /* to: bool = a compared with b, both of the type; any order with a NaN is false */
    IR_LABEL,
    IR_JUMP,
    IR_JUMP_IF, /* to label, when a is true */
    IR_JUMP_UNLESS,
    /* Every argument is one scalar. An aggregate is passed as the address of a copy that the
       caller made, and returned at an address that the caller passes first. */
    IR_CALL,    /* the function at index bits */
    IR_CALL_AT, /* the function whose address is a */
    IR_SUPPORT, /* bits: a support_which. It may end the run, and then does not come back */
    IR_RETURN   /* a, or nothing */
} ir_op;

typedef enum ir_comparison {
    IR_EQUAL,
    IR_NOT_EQUAL,
    IR_LESS,
    IR_LESS_EQUAL,
    IR_GREATER,
    IR_GREATER_EQUAL
} ir_comparison;

typedef struct ir_instruction {
    ir_op op;
    ir_type type; /* of the operands; a call's and a SUPPORT's is the result's, or NONE */
    ir_comparison comparison;
    ir_temp to;
    ir_temp a;
    ir_temp b;
    ir_label label;
    ir_address at;
    ir_address from;
    uint64_t bits;
    const ir_temp *args; /* CALL, CALL_AT and SUPPORT */
    size_t arg_count;
    ludo_node_id node; /* what it was made for; a call's is the call a fault report names */
} ir_instruction;

typedef struct ir_slot {
    uint32_t size;
    uint32_t align;
} ir_slot;

typedef struct ir_function {
    const char *name;  /* as the printed list has it: `fn turn` */
    ludo_node_id decl; /* the function's declaration, or 0 */
    ir_type *temps;    /* temp_count of them, the absent temp 0 included */
    size_t temp_count;
    size_t temp_capacity;
    ir_slot *slots;
    size_t slot_count;
    size_t slot_capacity;
    ir_instruction *instructions;
    size_t instruction_count;
    size_t instruction_capacity;
    ir_label label_count;
} ir_function;

/* What a fault's report has that is known ahead (ch5 6.5.1). What is not comes as arguments: the
   values, one for each name, and then the message where has_text says so. */
typedef struct ir_fault {
    ludo_fault kind;
    ludo_node_id node;
    ludo_token_kind operation;
    ludo_node_id message; /* the literal that an assert or a panic says, or 0 */
    bool has_text;        /* its message is worked out: the address of a support_view */
    size_t value_count;
    const char *names[FAULT_VALUE_MAX];
    bool is_signed[FAULT_VALUE_MAX];
} ir_fault;

/* Where the Lists are in a value of a type, which the run follows to know what is in use (heap.h).
   A type that can hold none has none. The one of a List's items may be its own: a struct may have a
   List of itself. */
typedef enum ir_owned_kind {
    IR_OWNED_LIST,
    IR_OWNED_ARRAY,
    IR_OWNED_PARTS /* a struct's fields, or what the variants of a sum type hold */
} ir_owned_kind;

typedef struct ir_owned_part {
    uint32_t offset;
    uint32_t tag; /* a variant's, where there is a tag */
    const struct ir_owned *of;
    const struct ir_owned_part *next;
} ir_owned_part;

typedef struct ir_owned {
    ir_owned_kind kind;
    uint32_t item_size;          /* a LIST's and an ARRAY's */
    uint64_t count;              /* an ARRAY's */
    const struct ir_owned *item; /* NULL when a LIST's items hold none */
    uint32_t tag_size;           /* PARTS: 0 without a tag, which is at the start */
    const ir_owned_part *parts;
} ir_owned;

/* How the type of a `persist` is made, for a reload to find each part of the value again in another
   build (persist.h). The items of a List may be of the shape that the List is in. */
typedef enum ir_shape_kind {
    IR_SHAPE_WHOLE, /* kept as it is, or not at all */
    IR_SHAPE_STRUCT,
    IR_SHAPE_ENUM,
    IR_SHAPE_OPTIONAL,
    IR_SHAPE_LIST
} ir_shape_kind;

/* A field, a variant, or one of the values that a variant holds. */
typedef struct ir_part {
    ludo_node_id node; /* its declaration, which has its name */
    uint32_t offset;
    bool has_default;
    const struct ir_shape *shape;
    const struct ir_part *parts; /* a variant's, which has no shape */
    const struct ir_part *next;
} ir_part;

typedef struct ir_shape {
    ir_shape_kind kind;
    ludo_type_id type;
    uint32_t size;
    uint32_t align;
    uint32_t tag_size;            /* an ENUM's and an OPTIONAL's, at its start */
    const ir_part *parts;         /* a STRUCT's fields, an ENUM's variants */
    const struct ir_shape *inner; /* a LIST's item, or what an OPTIONAL may hold */
    uint32_t inner_at;            /* and where that is in it */
    const struct ir_shape *next;  /* the list of all of them, which only lowering reads */
} ir_shape;

/* A constant or a top-level binding, and where it is in its area; or a `persist`, which has
   memory of its own. */
typedef struct ir_global {
    ludo_node_id node;
    ludo_type_id type;
    ir_address at;
    uint32_t size;
    uint32_t align;
    const ir_owned *owned; /* or NULL */
    const ir_shape *shape; /* a `persist`'s, or NULL */
} ir_global;

typedef struct ir_area {
    uint32_t size;
    uint32_t align;
} ir_area;

typedef struct ir_program {
    const ludo_checked_program *checked;
    ir_function **functions;
    size_t function_count;
    size_t function_capacity;
    size_t constants; /* the functions that begin a run, by index: this one gives every */
    size_t top_level; /* constant its value, and then top level runs */
    size_t frame;
    bool has_frame;
    ir_global *globals;
    size_t global_count;
    size_t global_capacity;
    size_t persist_count; /* in source order: a global's `which` says which it is */
    ir_area build;        /* IR_AT_GLOBAL */
    uint8_t *literals;
    size_t literal_size;
    size_t literal_capacity;
    ir_fault *faults;
    size_t fault_count;
    size_t fault_capacity;
} ir_program;

/* Adds an instruction, and a temp for its result when it has one and `to` names none. False
   when there is no memory. */
bool ludo_ir_emit(ludo_arena *arena, ir_function *function, ir_instruction it, ir_temp *result);

/* How many bytes a scalar of the type takes in memory. */
uint32_t ludo_ir_size(ir_type type);
bool ludo_ir_is_signed(ir_type type);
bool ludo_ir_is_float(ir_type type);

/* The size, or the offset, that is no smaller and is a multiple of align. */
static inline uint64_t ludo_ir_rounded(uint64_t size, uint32_t align) {
    return (size + align - 1) / align * align;
}

static inline ir_address ludo_ir_offset(ir_address at, uint32_t offset) {
    at.offset += offset;
    return at;
}

#endif
