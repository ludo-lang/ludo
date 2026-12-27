/* Lowering: a checked program becomes the instruction list. Only what the program can reach
   from its top level and its frame entry is lowered, each generic function once for each set
   of types. What is not built yet is refused, and the first refusal is the program's.

     lower.c            the program: what is reached, functions, top level, constants, `persist`
     lower_layout.c     how types lie in memory (ch3 8), and which are one scalar
     lower_stmt.c       statements
     lower_expr.c       the dispatch over expressions, places, literals, conversions
     lower_numbers.c    arithmetic, casts, comparison, `and`/`or`/`not`, vec2
     lower_calls.c      calls of the program's functions, and the constructors
     lower_facade.c     calls, constants and struct literals under `$.`
     lower_refuse.c     what a refusal says

   Private to src/compiler/. */
#ifndef LUDO_LOWER_H
#define LUDO_LOWER_H

#include "ir.h"
#include "support.h"
#include "text_out.h"

/* A fault's check jumps out of the way: the code that reports it is at the function's end. */
typedef struct cold_fault {
    ir_label label;
    uint32_t fault; /* the ir_fault's index */
    ir_temp values[FAULT_VALUE_MAX];
} cold_fault;

/* The function being lowered. */
typedef struct lowered_function {
    ir_function *ir;
    ludo_node_id generics; /* the generic-params, and what each stands for here, or 0 */
    const ludo_type_id *type_args;
    ludo_type_id result;
    ir_temp result_at; /* where an aggregate result goes, or 0 */
    bool is_top_level; /* its bindings are globals, which the frame entry reads (ch5 2.6) */
    cold_fault *faults;
    size_t fault_count;
    size_t fault_capacity;
} lowered_function;

/* One function for one set of type arguments. Its index is its function's in the program. */
typedef struct wanted_function {
    ludo_node_id decl;
    const ludo_type_id *type_args;
    size_t type_arg_count;
    size_t index;
} wanted_function;

typedef struct lowering {
    const ludo_checked_program *program;
    const ludo_ast_node *nodes;
    const ludo_node_fact *facts;
    ludo_arena *arena;
    ir_program *out;
    lowered_function *fn;
    ludo_node_id node;  /* what is being lowered, which each instruction is said to be for */
    ir_address *places; /* by the node that declares it: a binding's, a global's */
    wanted_function *wanted;
    size_t wanted_count;
    size_t wanted_capacity;
    size_t *constants; /* functions that each give one constant its value, in order */
    size_t constant_count;
    size_t constant_capacity;
    bool no_memory;
    const char *refused; /* the construct, or NULL */
    ludo_node_id refused_at;
} lowering;

/* How a value of a type is held. A scalar is computed with in a temp; UNIT is neither. */
typedef struct layout {
    uint32_t size;
    uint32_t align;
    ir_type scalar; /* NONE for what lives in memory only */
} layout;

/* ---- lower.c ---------------------------------------------------------------------------- */

/* UNCHECKED fills in *refusal. What *out has is the arena's. */
ludo_interp_status ludo_lower(const ludo_checked_program *program, ludo_arena *arena,
                              ir_program *out, ludo_diagnostic *refusal);

/* Adds an instruction. Its temp, or 0 when it has none. */
ir_temp ludo_lower_emit(lowering *l, ir_instruction it);
ir_temp ludo_lower_const(lowering *l, ir_type type, uint64_t bits);
ir_label ludo_lower_label(lowering *l);
void ludo_lower_place_label(lowering *l, ir_label label);
void ludo_lower_jump(lowering *l, ir_op op, ir_temp condition, ir_label label);
ir_temp ludo_lower_support(lowering *l, support_which which, ir_type result, const ir_temp *args,
                           size_t count);

/* Fresh memory of this frame. */
ir_address ludo_lower_slot(lowering *l, layout of);

/* The label a check jumps to when it fails. values are the report's, one for each name, and then
   the message's address where the fault has_text. */
ir_label ludo_lower_fault(lowering *l, const ir_fault *fault, const ir_temp *values);

/* Gives a binding its memory, once for each place it is declared in. */
ir_address ludo_lower_bind(lowering *l, ludo_node_id node, ludo_type_id type);

/* Where a constant is, which is lowered now if nothing named it yet. */
ir_address ludo_lower_constant(lowering *l, ludo_node_id decl);

/* The function's index in the program. It is lowered later if it is new. */
size_t ludo_lower_want(lowering *l, ludo_node_id decl, const ludo_type_id *type_args, size_t count);

/* ---- lower_layout.c --------------------------------------------------------------------- */

/* A type as this function's instance has it: a generic parameter is its argument. Every type
   that is read off a node goes through here. */
ludo_type_id ludo_lower_concrete(const lowering *l, ludo_type_id type);
ludo_type_id ludo_lower_type_of(const lowering *l, ludo_node_id node);
/* The same, with a `distinct` type as its base. */
const ludo_type *ludo_lower_base(const lowering *l, ludo_type_id type);
/* Refuses at node what cannot be laid out yet, and is then empty. */
layout ludo_lower_layout(lowering *l, ludo_type_id type, ludo_node_id node);
/* A field of a facade's struct: where it is in it. */
uint32_t ludo_lower_facade_offset(lowering *l, ludo_facade_type type, ludo_facade_field field,
                                  ludo_node_id node);

/* ---- lower_stmt.c, lower_expr.c --------------------------------------------------------- */

void ludo_lower_block(lowering *l, ludo_node_id block);
void ludo_lower_statement(lowering *l, ludo_node_id id);

/* An expression. A scalar is the temp that is returned. Anything else is written at `to`, which
   must be memory that the expression cannot read, and 0 is returned. */
ir_temp ludo_lower_expr(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_scalar(lowering *l, ludo_node_id id);
/* The same where a `want` is expected, with the conversions the checker lets be implied. */
ir_temp ludo_lower_as(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to);
/* And stored, whichever it is. */
void ludo_lower_into(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to);
/* For what it does only. */
void ludo_lower_effect(lowering *l, ludo_node_id id);
/* The memory that an expression names. One that names none is evaluated into memory of its own. */
ir_address ludo_lower_place(lowering *l, ludo_node_id id);

/* ---- One handler for each kind of expression; as ludo_lower_expr ------------------------ */

ir_temp ludo_lower_binary(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_unary(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_cast(lowering *l, ludo_node_id id, ir_address to);
/* `at = at op right`, for a compound assignment. */
void ludo_lower_compound(lowering *l, ludo_node_id id, ir_address at, ludo_type_id type,
                         ir_temp right, ir_address right_at);
ir_temp ludo_lower_call(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_facade_call(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_facade_value(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_facade_struct(lowering *l, ludo_node_id id, ir_address to);

/* ---- lower_refuse.c --------------------------------------------------------------------- */

/* what is in the message as it is: "a `while` loop". */
ir_temp ludo_lower_refuse(lowering *l, ludo_node_id node, const char *what);
/* before, then a name in backticks. */
ir_temp ludo_lower_refuse_named(lowering *l, ludo_node_id node, const char *before,
                                const char *name, size_t length);
/* Names the construct by the node's kind. */
ir_temp ludo_lower_refuse_node(lowering *l, ludo_node_id node);
/* A declaration that the checker left pending: the innermost node it did not check. */
void ludo_lower_refuse_pending(lowering *l, ludo_node_id decl);
bool ludo_lower_refusal(const lowering *l, ludo_diagnostic *out);

/* ---- The tree --------------------------------------------------------------------------- */

static inline ludo_ast_kind ludo_lower_kind(const lowering *l, ludo_node_id id) {
    return l->nodes[id].kind;
}

static inline ludo_node_id ludo_lower_first(const lowering *l, ludo_node_id id) {
    return l->nodes[id].first_child;
}

static inline ludo_node_id ludo_lower_next(const lowering *l, ludo_node_id id) {
    return l->nodes[id].next_sibling;
}

static inline ludo_node_id ludo_lower_child(const lowering *l, ludo_node_id id,
                                            ludo_ast_kind kind) {
    ludo_node_id it = ludo_lower_first(l, id);
    while (it != 0 && ludo_lower_kind(l, it) != kind) {
        it = ludo_lower_next(l, it);
    }
    return it;
}

static inline ludo_token_kind ludo_lower_token(const lowering *l, ludo_node_id id) {
    const ludo_token *token = ludo_program_token(l->program, id);
    return token != NULL ? token->kind : LUDO_TOK_EOF;
}

/* A call's arguments: `a.f(b)` that means f(a, b) has its receiver first (ch2 13.1). */
static inline ludo_node_id ludo_lower_first_argument(const lowering *l, ludo_node_id call) {
    const ludo_node_id callee = ludo_lower_first(l, call);
    return l->facts[call].ref == LUDO_REF_UFCS ? ludo_lower_first(l, callee)
                                               : ludo_lower_next(l, callee);
}

static inline ludo_node_id ludo_lower_next_argument(const lowering *l, ludo_node_id call,
                                                    ludo_node_id it) {
    const ludo_node_id callee = ludo_lower_first(l, call);
    return l->facts[call].ref == LUDO_REF_UFCS && it == ludo_lower_first(l, callee)
               ? ludo_lower_next(l, callee)
               : ludo_lower_next(l, it);
}

#endif
