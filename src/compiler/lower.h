/* Lowering: a checked program becomes the instruction list. Only what the program can reach
   from its top level and its frame entry is lowered, each generic function once for each set
   of types. What is not built yet is refused, and the first refusal is the program's.

     lower.c            the program: what is reached, functions, top level, constants, `persist`
     lower_layout.c     how types lie in memory (ch3 8), and which are one scalar
     lower_declared.c   the same for structs, enums, arrays, groups, `?T` and `T rescue E`
     lower_stmt.c       statements
     lower_loops.c      `while`, `for`, `break` and `continue`
     lower_enums.c      an enum's variants, and `match`
     lower_absence.c    `?T` and `T rescue E`: made, `or`, `?.`, `rescue`, a condition that binds
     lower_expr.c       the dispatch over expressions, literals, conversions
     lower_places.c     what names memory: bindings, fields, items; and views
     lower_numbers.c    arithmetic, casts, comparison, `and`/`or`/`not`, vec2
     lower_calls.c      calls of the program's functions, and the constructors
     lower_aggregate.c  `{...}`: structs and arrays
     lower_lists.c      `List`: made, and its methods
     lower_text.c       `format`, `TextBuf` and `chars()`
     lower_owned.c      where the Lists are in what outlives a turn
     lower_shapes.c     what a reload needs to rebuild a `persist` whose type changed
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

/* Where a `break` and a `continue` go. */
typedef struct lowered_loop {
    ir_label done;
    ir_label again;
} lowered_loop;

/* The function being lowered. */
typedef struct lowered_function {
    ir_function *ir;
    ludo_node_id generics; /* the generic-params, and what each stands for here, or 0 */
    const ludo_type_id *type_args;
    ludo_type_id result;
    ir_temp result_at; /* where an aggregate result goes, or 0 */
    lowered_loop loop; /* the innermost one */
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

/* How a value of a type is held. A scalar is computed with in a temp; UNIT is neither. */
typedef struct layout {
    uint32_t size;
    uint32_t align;
    ir_type scalar; /* NONE for what lives in memory only */
} layout;

/* A List type that was looked into (lower_owned.c). */
typedef struct owned_list_type {
    ludo_type_id type;
    const ir_owned *of;
    struct owned_list_type *next;
} owned_list_type;

typedef struct lowering {
    ludo_instance_types instances;
    const ludo_checked_program *program; /* its, with the types that instances of generics added */
    const ludo_ast_node *nodes;
    const ludo_node_fact *facts;
    ludo_arena *arena;
    ir_program *out;
    lowered_function *fn;
    ludo_node_id persist; /* the one whose initialiser is being lowered, or 0 */
    owned_list_type *owned_lists;
    const ir_shape *shapes;
    ludo_node_id node;  /* what is being lowered, which each instruction is said to be for */
    ir_address *places; /* by the node that declares it: a binding's, a global's */
    layout *layouts;    /* by type id: a declared type's, once it is known. align is 0 before */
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

/* ---- lower.c ---------------------------------------------------------------------------- */

/* UNCHECKED fills in *refusal. What *out has is the arena's. */
ludo_interp_status ludo_lower(const ludo_checked_program *program, ludo_arena *arena,
                              ir_program *out, ludo_diagnostic *refusal);

/* Adds an instruction. Its temp, or 0 when it has none. */
ir_temp ludo_lower_emit(lowering *l, ir_instruction it);
ir_temp ludo_lower_load(lowering *l, ir_type type, ir_address at);
void ludo_lower_store(lowering *l, ir_type type, ir_address at, ir_temp value);
ir_temp ludo_lower_const(lowering *l, ir_type type, uint64_t bits);
ir_temp ludo_lower_address_of(lowering *l, ir_address at);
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
ludo_type_id ludo_lower_concrete(lowering *l, ludo_type_id type);
ludo_type_id ludo_lower_type_of(lowering *l, ludo_node_id node);
/* What a type is. A call, and not an index, because the id may be of a type that was made just now
   and moved the table. */
static inline const ludo_type *ludo_lower_shape(const lowering *l, ludo_type_id type) {
    return &l->program->types[type];
}
/* The same, with a `distinct` type as its base. */
const ludo_type *ludo_lower_base(const lowering *l, ludo_type_id type);
/* Refuses at node what cannot be laid out yet, and is then empty. */
layout ludo_lower_layout(lowering *l, ludo_type_id type, ludo_node_id node);
layout ludo_lower_view_layout(void);
/* A field of a facade's struct: where it is in it. */
uint32_t ludo_lower_facade_offset(ludo_facade_type type, ludo_facade_field field);

/* ---- lower_declared.c ------------------------------------------------------------------- */

/* A struct's, an enum's, an array's, a group's, a `?T`'s or a `T rescue E`'s. */
layout ludo_lower_made_layout(lowering *l, ludo_type_id type, ludo_node_id node);
/* Where a field of a declared struct is in it. */
uint32_t ludo_lower_field_offset(lowering *l, ludo_type_id type, ludo_node_id field);
/* Where a value of several that a function returns is. */
uint32_t ludo_lower_member_offset(lowering *l, ludo_type_id group, size_t index, ludo_node_id node);
/* The type of an enum's tag, which is at its start. */
ir_type ludo_lower_tag(const lowering *l, ludo_type_id type);
/* Where a part of what a variant holds is in the enum. */
uint32_t ludo_lower_payload_offset(lowering *l, ludo_type_id type, ludo_node_id variant,
                                   ludo_node_id part);
/* Where what a `?T` or a `T rescue E` holds is in it, whichever it is. The tag, at its start, is
   an IR_BOOL: whether the T is there, or whether it failed (ch3 8.5). */
uint32_t ludo_lower_held_offset(lowering *l, ludo_type_id type, ludo_node_id node);
/* Where the length of a TextBuf is, after its bytes (ch2 17.6). */
uint32_t ludo_lower_text_offset(lowering *l, ludo_type_id type);
/* An array's, a view's or a List's element. */
ludo_type_id ludo_lower_element(lowering *l, ludo_type_id type);

/* ---- lower_owned.c ---------------------------------------------------------------------- */

/* NULL for a type that can hold no List. */
const ir_owned *ludo_lower_owned(lowering *l, ludo_type_id type, ludo_node_id node);

/* ---- lower_shapes.c --------------------------------------------------------------------- */

/* The same one for the same type. */
const ir_shape *ludo_lower_persist_shape(lowering *l, ludo_type_id type, ludo_node_id node);
/* Where a reload changed that `persist`'s type: works out the defaults of the fields that its items
   may have gained, and hands them to the run. */
void ludo_lower_persist_defaults(lowering *l, const ir_shape *shape, ir_temp which);

/* ---- lower_stmt.c, lower_expr.c --------------------------------------------------------- */

void ludo_lower_block(lowering *l, ludo_node_id block);
void ludo_lower_statement(lowering *l, ludo_node_id id);

/* lower_loops.c */
void ludo_lower_while(lowering *l, ludo_node_id id);
void ludo_lower_for(lowering *l, ludo_node_id id);
void ludo_lower_leave_turn(lowering *l, ludo_node_id id);
/* lower_enums.c */
void ludo_lower_match(lowering *l, ludo_node_id id);

/* An expression. A scalar is the temp that is returned. Anything else is written at `to`, which
   must be memory that the expression cannot read, and 0 is returned. */
ir_temp ludo_lower_expr(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_scalar(lowering *l, ludo_node_id id);
/* The same where a `want` is expected, with the conversions the checker lets be implied. */
ir_temp ludo_lower_as(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to);
/* And stored, whichever it is. */
void ludo_lower_into(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to);
/* A string literal's bytes in the program's, and how many. What is lowered next may move
   out->literals. */
ir_address ludo_lower_literal_bytes(lowering *l, ludo_node_id id, size_t *count);
/* For what it does only. */
void ludo_lower_effect(lowering *l, ludo_node_id id);

/* ---- lower_absence.c ------------------------------------------------------------------- */

/* What an `if`, a modifier or a `while` asks: goes on where it holds, with the name that it may
   bind, and to otherwise where it does not. */
void ludo_lower_condition(lowering *l, ludo_node_id id, ir_label otherwise);
/* The expression where a `?T` or a `T rescue E`, which it is not itself, is wanted (ch2 9.11,
   10.6.1). */
void ludo_lower_wrapped(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to);
/* `none` and `some(x)`. */
void ludo_lower_optional(lowering *l, ludo_node_id id, ir_address to);
/* `a or b` on a `?T`, and `f() rescue ...`. */
ir_temp ludo_lower_fallback(lowering *l, ludo_node_id id, ir_address to);
/* A link of a `?.` chain. */
bool ludo_lower_is_chained(const lowering *l, ludo_node_id id);
void ludo_lower_chain(lowering *l, ludo_node_id id, ir_address to);

/* ---- lower_places.c --------------------------------------------------------------------- */

/* The memory that an expression names. One that names none is evaluated into memory of its own. */
ir_address ludo_lower_place(lowering *l, ludo_node_id id);
/* A value in memory: what it is, and where. */
typedef struct typed_place {
    ludo_type_id type;
    ir_address at;
} typed_place;
typed_place ludo_lower_typed_place(lowering *l, ludo_node_id id);
bool ludo_lower_names_a_place(const lowering *l, ludo_node_id id);
/* The member that a node names, of a value. */
ir_address ludo_lower_member(lowering *l, ludo_node_id id, typed_place of);
/* What the place that id names holds, copied out of it; as ludo_lower_expr. */
ir_temp ludo_lower_read(lowering *l, ludo_node_id id, layout of, ir_address to);
/* A value of the type, copied from one place to another. */
void ludo_lower_copy(lowering *l, ludo_type_id type, ir_address to, ir_address from,
                     ludo_node_id node);

/* What an index, a slice, a `for` and `.len` read: the items of an array or a List, or behind a
   view. */
typedef struct lowered_items {
    ir_address first;
    ir_temp count; /* a u64 */
} lowered_items;
/* A type that has none is refused at node. */
lowered_items ludo_lower_items(lowering *l, typed_place of, ludo_node_id node);
/* The same of what begins as a view does: a view, a string or a List. */
lowered_items ludo_lower_view_items(lowering *l, ir_address at);
void ludo_lower_store_view(lowering *l, ir_address to, lowered_items of);
/* `.len` of a value. */
ir_temp ludo_lower_count(lowering *l, typed_place of, ludo_node_id node);
/* The fault of node unless the index is of one of count items. */
void ludo_lower_check_index(lowering *l, ludo_node_id node, ir_temp index, ir_temp count);
/* An item, of size bytes. The index was checked. */
ir_address ludo_lower_item(lowering *l, lowered_items of, uint32_t size, ir_temp index);

/* An array, a List, a string or a view as a view, written at `to`. */
void ludo_lower_view(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_slice(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_len(lowering *l, ludo_node_id id);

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
void ludo_lower_store_paint(lowering *l, ir_address to, ludo_paint_kind kind, ir_temp value);
ir_temp ludo_lower_aggregate(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_variant(lowering *l, ludo_node_id id, ir_address to);

/* lower_lists.c */
ir_temp ludo_lower_list_method(lowering *l, ludo_node_id id, ir_address to);
void ludo_lower_list_from(lowering *l, ludo_node_id id, ir_address to);
/* lower_text.c */
void ludo_lower_format(lowering *l, ludo_node_id id, ir_address to);
ir_temp ludo_lower_text_method(lowering *l, ludo_node_id id, ir_address to);
void ludo_lower_empty_text(lowering *l, ludo_node_id id, ir_address to);
void ludo_lower_chars(lowering *l, ludo_node_id id, ir_address to);
ir_address ludo_lower_text_length(lowering *l, typed_place of);

/* ---- lower_refuse.c --------------------------------------------------------------------- */

/* what is in the message as it is: "a `while` loop". */
ir_temp ludo_lower_refuse(lowering *l, ludo_node_id node, const char *what);
/* before, then a name in backticks. */
ir_temp ludo_lower_refuse_named(lowering *l, ludo_node_id node, const char *before,
                                const char *name, size_t length);
/* before, then a type as a program spells it. */
ir_temp ludo_lower_refuse_type(lowering *l, ludo_node_id node, const char *before,
                               ludo_type_id type);
/* Names the construct by the node's kind, or by its own word in the source. */
ir_temp ludo_lower_refuse_node(lowering *l, ludo_node_id node);
/* A declaration that the checker left PENDING, and a PENDING type of something at node: what they
   wait for, at its own place. */
void ludo_lower_refuse_pending(lowering *l, ludo_node_id decl);
void ludo_lower_refuse_unread(lowering *l, ludo_type_id type, ludo_node_id node);
/* The diagnostic, whose message ends with advice. False when there is no memory for it. */
bool ludo_refusal(const ludo_checked_program *program, ludo_arena *arena, ludo_node_id node,
                  const char *what, const char *advice, ludo_diagnostic *out);
/* The advice for a program that is not compiled: whether the interpreter gets further. */
const char *ludo_refusal_advice(const ludo_checked_program *program);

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
