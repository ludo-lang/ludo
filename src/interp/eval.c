/* The tree-walking evaluator (#143 is band 1).

   It reads the checker's facts and never re-derives them: what a name refers
   to, which field a member selects and which variant a pattern names are all
   answers the checker already wrote down. It runs only CHECKED declarations.

   Aggregates are copied when a value is read out of a place, so a value never
   aliases a place; a view aliases what it reads, which is what a view is
   (ch3 6).

   What runs outside a frame allocates for the interpreter's life: constants,
   top level, and what a caller builds. A turn allocates from an arena that ends
   with it, and first each persist the turn could write is copied out whole
   (settle), into an arena of its own that replaces the one before. */
#include "camera.h"
#include "fault.h"
#include "ludo_arena.h"
#include "ludo_interp.h"
#include "made_image.h"
#include "pixels.h"
#include "slice.h"
#include "stack.h"
#include "target.h"
#include "text.h"
#include "voice.h"

#include <stdint.h>
#include <string.h>

typedef struct slot {
    ludo_node_id def;
    ludo_value *value; /* its own cell, so a REF outlives the slots growing */
} slot;

/* A call to a generic carries its instance's type arguments (ch2 5.1): the
   monomorphisation a codegen would emit, kept as data, so a constraint member
   dispatches statically by them (ch2 6.3) rather than by any value. */
typedef struct frame {
    slot *slots;
    size_t count;
    size_t capacity;
    ludo_node_id generics;
    const ludo_type_id *type_args;
} frame;

typedef enum flow { FLOW_NORMAL, FLOW_RETURN, FLOW_BREAK, FLOW_CONTINUE, FLOW_STOP } flow;

/* The memory one persist reached as the last turn that marked it ended. Empty
   until there is one: top level's values are in the interpreter's arena, where a
   top-level view may read them for as long as the program runs. */
typedef struct store {
    struct store *next;
    ludo_node_id decl;
    ludo_arena arena;
    bool marked; /* by this turn, so it may reach the turn's memory */
} store;

/* The view that a program has of a pixel image, as values: `memory` is the host's, and gets them
   when somebody looks (ch6 4.9.3, 4.9.5). */
typedef struct own_pixels {
    ludo_image_id image; /* NONE once the image has another size */
    ludo_value *items;
    size_t count;
    uint32_t *memory;
    bool lent;  /* in this frame, or by top level while that runs */
    bool drawn; /* in this frame, which does not look again */
} own_pixels;

struct ludo_interp {
    ludo_arena arena;   /* for the interpreter's life */
    ludo_arena turn;    /* until the running frame ends */
    ludo_arena retired; /* what the last turn gave back (ludo_arena_retire) */
    ludo_arena *into;   /* where an allocation goes now */
    store *stores;      /* one per persist */
    ludo_instance_types instances;
    const ludo_checked_program *program; /* its, with the types that instances added */
    const ludo_ast *ast;
    const ludo_node_fact *facts;
    const ludo_host *host;
    const ludo_host_constants *constants;
    bool *executed;
    /* Per declaration node: a constant's or an extern's value, and a persist's
       place, which is what survives from one frame to the next (ch5 4.1). */
    ludo_value *globals;
    ludo_value returned;
    ludo_type_id result_type;  /* the running function's declared result */
    ludo_interp_status status; /* why the last FLOW_STOP stopped */
    fault_state fault;
    uint64_t frames;        /* the frame entry's calls so far, the running one included */
    frame top;              /* the entry file's top-level bindings, kept for the frame (ch5 2.6) */
    size_t allocations;     /* the program's allocating calls so far (ch3 11.6) */
    ludo_node_id persist;   /* the persist whose initialiser is running, or 0 */
    ludo_node_id host_call; /* the call under `$.` that is being made, or 0 */
    const void *stack_low;  /* stack.h */
    uintptr_t stack_end;
    size_t nesting;       /* the expressions and statements that are being evaluated */
    ludo_targets targets; /* what each shows now (ch6 4.2.9) */
    own_pixels *own;      /* top level's, and then this frame's */
    size_t own_count;
    size_t own_at_top;
    size_t own_capacity;
    const ludo_frame_input *input; /* this turn's latch (ch6 6.8.1); NULL outside a frame */
};

/* ---- Small helpers --------------------------------------------------------- */

static const ludo_ast_node *at(const ludo_interp *in, ludo_node_id id) {
    return &in->ast->nodes[id];
}

static ludo_ast_kind kind_of(const ludo_interp *in, ludo_node_id id) {
    return id == 0 ? LUDO_AST_ERROR : at(in, id)->kind;
}

static ludo_node_id first(const ludo_interp *in, ludo_node_id id) {
    return id == 0 ? 0 : at(in, id)->first_child;
}

static ludo_node_id next(const ludo_interp *in, ludo_node_id id) {
    return at(in, id)->next_sibling;
}

static ludo_node_id child_of_kind(const ludo_interp *in, ludo_node_id id, ludo_ast_kind kind) {
    for (ludo_node_id it = first(in, id); it != 0; it = next(in, it)) {
        if (kind_of(in, it) == kind) {
            return it;
        }
    }
    return 0;
}

static const ludo_type *type_at(const ludo_interp *in, ludo_type_id id) {
    return &in->program->types[id];
}

static ludo_type_kind tkind(const ludo_interp *in, ludo_type_id id) {
    return in->program->types[id].kind;
}

static ludo_token_kind token_kind(const ludo_interp *in, ludo_node_id id) {
    const ludo_token *token = ludo_program_token(in->program, id);
    return token != NULL ? token->kind : LUDO_TOK_EOF;
}

static flow stop(ludo_interp *in, ludo_interp_status status) {
    in->status = status;
    return FLOW_STOP;
}

static flow fault(ludo_interp *in, ludo_fault why) {
    in->fault.kind = why;
    return stop(in, LUDO_INTERP_FAULT);
}

/* One of the values that made it a fault (ch5 6.5.1). */
static void note_value(ludo_interp *in, const char *name, uint64_t bits, bool is_signed) {
    in->fault.values[in->fault.value_count++] = (ludo_fault_value){name, bits, is_signed};
}

static flow out_of_bounds(ludo_interp *in, uint64_t index, uint64_t length) {
    note_value(in, "index", index, false);
    note_value(in, "length", length, false);
    return fault(in, LUDO_FAULT_OUT_OF_BOUNDS);
}

/* What the evaluator asserts for a call under `$.`, which has no message of its own. */
static flow refuse(ludo_interp *in, const char *reason) {
    in->fault.reason = reason;
    return fault(in, LUDO_FAULT_ASSERT);
}

static void begin_run(ludo_interp *in) {
    in->status = LUDO_INTERP_OK;
    in->fault = (fault_state){0};
    in->stack_end = ludo_stack_end(in->stack_low);
}

/* The first node to see a fault pass is the innermost one. */
static flow blame(ludo_interp *in, ludo_node_id id, flow result) {
    if (result == FLOW_STOP && in->status == LUDO_INTERP_FAULT && in->fault.node == 0) {
        in->fault.node = id;
    }
    return result;
}

static ludo_value *items(ludo_interp *in, size_t count) {
    if (count == 0) {
        return NULL;
    }
    if (count > SIZE_MAX / sizeof(ludo_value)) {
        return NULL;
    }
    ludo_value *made = ludo_arena_alloc(in->into, count * sizeof *made);
    if (made != NULL) {
        memset(made, 0, count * sizeof *made);
    }
    return made;
}

/* Reading a value out of a place copies what it owns, so writing the copy
   never writes the place. A view's items are borrowed and stay shared. A List's
   copy has the room the List had, which is what a program that reserved or
   emptied it counts on (ch3 11.7, 11.13.5). */
static bool copy(ludo_interp *in, const ludo_value *from, ludo_value *to) {
    *to = *from;
    if (from->kind != LUDO_VALUE_AGGREGATE && from->kind != LUDO_VALUE_LIST) {
        return true;
    }
    size_t room = from->count;
    if (from->kind == LUDO_VALUE_LIST && from->as.bits > room) {
        room = (size_t)from->as.bits;
    }
    to->items = items(in, room);
    if (to->items == NULL && room != 0) {
        return false;
    }
    for (size_t i = 0; i < from->count; i++) {
        if (!copy(in, &from->items[i], &to->items[i])) {
            return false;
        }
    }
    return true;
}

static ludo_value unit(void) { return (ludo_value){.kind = LUDO_VALUE_UNIT}; }

static ludo_value boolean(bool value) {
    return (ludo_value){
        .kind = LUDO_VALUE_BOOL, .type = LUDO_TYPE_ID_OF(LUDO_TYPE_BOOL), .as.boolean = value};
}

static ludo_value number(ludo_type_id type, double value) {
    return (ludo_value){.kind = LUDO_VALUE_FLOAT, .type = type, .as.number = value};
}

static ludo_value integer(ludo_type_id type, uint64_t bits) {
    return (ludo_value){.kind = LUDO_VALUE_INT, .type = type, .as.bits = bits};
}

ludo_value ludo_value_f32(float value) { return number(LUDO_TYPE_ID_OF(LUDO_TYPE_F32), value); }

ludo_value ludo_value_ref(ludo_value *place) {
    return (ludo_value){.kind = LUDO_VALUE_REF, .type = place->type, .as.ref = place};
}

static bool make_vec2(ludo_interp *in, float x, float y, ludo_value *out) {
    ludo_value *parts = items(in, 2);
    if (parts == NULL) {
        return false;
    }
    parts[0] = ludo_value_f32(x);
    parts[1] = ludo_value_f32(y);
    *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                        .type = LUDO_TYPE_ID_OF(LUDO_TYPE_VEC2),
                        .count = 2,
                        .items = parts};
    return true;
}

ludo_value ludo_value_vec2(ludo_interp *interp, float x, float y) {
    ludo_value out = unit();
    (void)make_vec2(interp, x, y, &out);
    return out;
}

/* ---- Frames ----------------------------------------------------------------- */

static slot *find(frame *f, ludo_node_id def) {
    for (size_t i = f->count; i != 0; i--) {
        if (f->slots[i - 1].def == def) {
            return &f->slots[i - 1];
        }
    }
    return NULL;
}

/* Node ids are unique per program, so a definition keys its slot directly; a
   loop that binds the same node again overwrites it. */
static bool bind(ludo_interp *in, frame *f, ludo_node_id def, ludo_value value) {
    in->executed[def] = true;
    slot *existing = find(f, def);
    if (existing != NULL) {
        *existing->value = value;
        return true;
    }
    ludo_value *cell = items(in, 1);
    if (cell == NULL) {
        return false;
    }
    *cell = value;
    if (f->count == f->capacity) {
        size_t capacity = f->capacity == 0 ? 16 : f->capacity * 2;
        slot *grown = ludo_arena_alloc(in->into, capacity * sizeof *grown);
        if (grown == NULL) {
            return false;
        }
        if (f->count != 0) {
            memcpy(grown, f->slots, f->count * sizeof *grown);
        }
        f->slots = grown;
        f->capacity = capacity;
    }
    f->slots[f->count++] = (slot){def, cell};
    return true;
}

/* ---- Arithmetic --------------------------------------------------------------
   ch2 8.3: integer overflow is checked always, in every layer; ch2 2.5: float
   arithmetic is evaluated exactly as written, at the type's own width. */

static unsigned width(ludo_type_kind kind) {
    static const unsigned bits[] = {8, 16, 32, 64, 8, 16, 32, 64, 64};
    return bits[(size_t)kind - (size_t)LUDO_TYPE_I8];
}

static bool is_signed(ludo_type_kind kind) { return kind >= LUDO_TYPE_I8 && kind <= LUDO_TYPE_I64; }

/* The operation itself is the frontend's, shared with the constant folder
   (ch4 12.10); here an ill-defined one is a fault. */
static flow int_op(ludo_interp *in, ludo_token_kind op, ludo_type_id type, uint64_t a, uint64_t b,
                   ludo_value *out) {
    uint64_t r = 0;
    ludo_integer_status status = ludo_integer_op(tkind(in, type), op, a, b, &r);
    if (status != LUDO_INTEGER_OK) {
        in->fault.operation = op;
        note_value(in, "left", a, is_signed(tkind(in, type)));
        note_value(in, "right", b, is_signed(tkind(in, type)));
        return fault(in, status == LUDO_INTEGER_OVERFLOW ? LUDO_FAULT_OVERFLOW
                                                         : LUDO_FAULT_DIVISION_BY_ZERO);
    }
    *out = integer(type, r);
    return FLOW_NORMAL;
}

/* The representation of a value of type, for arithmetic: a distinct type
   computes as its base (ch2 3.1, 2.9.5). */
static ludo_type_id base_of(const ludo_interp *in, ludo_type_id type) {
    while (tkind(in, type) == LUDO_TYPE_DISTINCT) {
        type = type_at(in, type)->inner;
    }
    return type;
}

static flow arithmetic(ludo_interp *in, ludo_token_kind op, ludo_type_id type, const ludo_value *a,
                       const ludo_value *b, ludo_value *out) {
    ludo_type_id base = base_of(in, type);
    ludo_type_kind kind = tkind(in, base);
    if (kind == LUDO_TYPE_VEC2) {
        /* ch2 16.1: + and - elementwise, * by a scalar, and nothing else. */
        float x;
        float y;
        if (b->kind == LUDO_VALUE_FLOAT) {
            x = (float)a->items[0].as.number * (float)b->as.number;
            y = (float)a->items[1].as.number * (float)b->as.number;
        } else {
            x = (float)ludo_float_op(LUDO_TYPE_F32, op, a->items[0].as.number,
                                     b->items[0].as.number);
            y = (float)ludo_float_op(LUDO_TYPE_F32, op, a->items[1].as.number,
                                     b->items[1].as.number);
        }
        return make_vec2(in, x, y, out) ? FLOW_NORMAL : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    if (kind == LUDO_TYPE_F32 || kind == LUDO_TYPE_F64) {
        *out = number(type, ludo_float_op(kind, op, a->as.number, b->as.number));
        return FLOW_NORMAL;
    }
    flow result = int_op(in, op, base, a->as.bits, b->as.bits, out);
    out->type = type;
    return result;
}

static bool compare(const ludo_value *a, const ludo_value *b, ludo_token_kind op, bool is_float,
                    bool is_signed_int) {
    int order;
    if (a->kind == LUDO_VALUE_BOOL) {
        order = (int)a->as.boolean - (int)b->as.boolean;
    } else if (is_float) {
        if (op == LUDO_TOK_BANG_EQ) {
            return !(a->as.number == b->as.number);
        }
        /* IEEE: every ordered comparison with a NaN is false (ch2 2.5). */
        return op == LUDO_TOK_EQ_EQ   ? a->as.number == b->as.number
               : op == LUDO_TOK_LT    ? a->as.number < b->as.number
               : op == LUDO_TOK_LT_EQ ? a->as.number <= b->as.number
               : op == LUDO_TOK_GT    ? a->as.number > b->as.number
                                      : a->as.number >= b->as.number;
    } else if (is_signed_int) {
        int64_t x = (int64_t)a->as.bits;
        int64_t y = (int64_t)b->as.bits;
        order = x < y ? -1 : x > y ? 1 : 0;
    } else {
        order = a->as.bits < b->as.bits ? -1 : a->as.bits > b->as.bits ? 1 : 0;
    }
    return op == LUDO_TOK_EQ_EQ     ? order == 0
           : op == LUDO_TOK_BANG_EQ ? order != 0
           : op == LUDO_TOK_LT      ? order < 0
           : op == LUDO_TOK_LT_EQ   ? order <= 0
           : op == LUDO_TOK_GT      ? order > 0
                                    : order >= 0;
}

/* ---- Expressions -------------------------------------------------------------- */

static flow eval(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out);
static flow eval_kind(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out);
static flow eval_as(ludo_interp *in, frame *f, ludo_node_id id, ludo_type_id to, ludo_value *out);
static flow exec_block(ludo_interp *in, frame *f, ludo_node_id block);
static flow load_const(ludo_interp *in, ludo_node_id id);
static flow call(ludo_interp *in, ludo_node_id decl, const ludo_type_id *type_args,
                 const ludo_value *args, size_t count, ludo_value *out);

static flow eval_literal(ludo_interp *in, ludo_node_id id, ludo_value *out) {
    ludo_token_kind token = token_kind(in, id);
    ludo_type_id type = in->facts[id].type;
    if (token == LUDO_TOK_KW_TRUE || token == LUDO_TOK_KW_FALSE) {
        *out = boolean(token == LUDO_TOK_KW_TRUE);
        return FLOW_NORMAL;
    }
    ludo_type_id base = base_of(in, type);
    size_t length = 0;
    const char *text = ludo_program_text(in->program, id, &length);
    if (token == LUDO_TOK_FLOAT || tkind(in, base) == LUDO_TYPE_F32 ||
        tkind(in, base) == LUDO_TYPE_F64) {
        double value;
        uint64_t whole = 0;
        if (token == LUDO_TOK_FLOAT) {
            value = ludo_literal_float(text, length, tkind(in, base) == LUDO_TYPE_F32);
        } else {
            (void)ludo_literal_integer(text, length, &whole);
            value = (double)whole;
        }
        *out = number(type, tkind(in, base) == LUDO_TYPE_F32 ? (double)(float)value : value);
        return FLOW_NORMAL;
    }
    if (token == LUDO_TOK_INT) {
        uint64_t value = 0;
        (void)ludo_literal_integer(text, length, &value);
        *out = integer(type, value);
        return FLOW_NORMAL;
    }
    if (token == LUDO_TOK_STRING) {
        *out = (ludo_value){.kind = LUDO_VALUE_STRING, .type = type, .as.node = id};
        return FLOW_NORMAL;
    }
    return stop(in, LUDO_INTERP_UNCHECKED);
}

static flow optional(ludo_interp *in, ludo_type_id type, const ludo_value *present,
                     ludo_value *out) {
    if (present == NULL) {
        *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE, .type = type, .tag = 0};
        return FLOW_NORMAL;
    }
    ludo_value *payload = items(in, 1);
    if (payload == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    payload[0] = *present;
    *out = (ludo_value){
        .kind = LUDO_VALUE_AGGREGATE, .type = type, .tag = 1, .count = 1, .items = payload};
    return FLOW_NORMAL;
}

static size_t optional_depth(const ludo_interp *in, ludo_type_id type) {
    size_t depth = 0;
    while (type != 0 && tkind(in, type) == LUDO_TYPE_OPTIONAL) {
        type = type_at(in, type)->inner;
        depth++;
    }
    return depth;
}

/* ch2 9.11: a T used where ?T is expected is present. Injection is by static
   type and never flattens, so the count of ?s between the two static types is
   how many times the value is wrapped -- never the value's own type, which in
   a generic body names the parameter rather than its argument. */
static flow coerce(ludo_interp *in, ludo_type_id to, ludo_type_id from, ludo_value *value);

/* ch2 10.6.1: into T rescue E by the value's static type -- E is a failure,
   anything else a success, itself injected into T. */
static flow inject(ludo_interp *in, ludo_type_id to, ludo_type_id from, ludo_value *value) {
    const ludo_type *fallible = type_at(in, to);
    bool failure = from == fallible->error;
    if (!failure) {
        flow result = coerce(in, fallible->inner, from, value);
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    ludo_value *payload = items(in, 1);
    if (payload == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    payload[0] = *value;
    *value = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                          .type = to,
                          .tag = failure ? 1u : 0u,
                          .count = 1,
                          .items = payload};
    return FLOW_NORMAL;
}

/* ch3 6.1: a view of an array or a List is the same items, borrowed. */
static void lend(ludo_type_id view, ludo_value *value) {
    *value = (ludo_value){
        .kind = LUDO_VALUE_VIEW, .type = view, .count = value->count, .items = value->items};
}

/* The bytes of a string literal. NULL when there is no memory. */
static const uint8_t *literal_bytes(ludo_interp *in, ludo_node_id literal, size_t *count) {
    size_t length = 0;
    const char *text = ludo_program_text(in->program, literal, &length);
    uint8_t *bytes = ludo_arena_alloc(in->into, length + 1);
    *count = bytes != NULL ? ludo_literal_string(text, length, bytes) : 0;
    return bytes;
}

/* A []u8 over a copy of the bytes. */
static bool copy_bytes(ludo_interp *in, ludo_type_id view, const uint8_t *bytes, size_t count,
                       ludo_value *out) {
    ludo_value *made = items(in, count);
    if (count != 0 && made == NULL) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        made[i] = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U8), bytes[i]);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_VIEW, .type = view, .count = count, .items = made};
    return true;
}

static flow view_bytes(ludo_interp *in, ludo_type_id view, const uint8_t *bytes, size_t count,
                       ludo_value *out) {
    return copy_bytes(in, view, bytes, count, out) ? FLOW_NORMAL
                                                   : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
}

/* ch2 17.2: a string where a []u8 is expected is a view of its bytes. */
static flow widen(ludo_interp *in, ludo_type_id view, ludo_value *value) {
    size_t count = 0;
    const uint8_t *bytes = literal_bytes(in, value->as.node, &count);
    return bytes != NULL ? view_bytes(in, view, bytes, count, value)
                         : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
}

static flow coerce(ludo_interp *in, ludo_type_id to, ludo_type_id from, ludo_value *value) {
    if (value->kind == LUDO_VALUE_STRING && tkind(in, from) == LUDO_TYPE_STRING) {
        ludo_type_id view = to;
        while (tkind(in, view) == LUDO_TYPE_OPTIONAL) {
            view = type_at(in, view)->inner;
        }
        if (tkind(in, view) == LUDO_TYPE_VIEW) {
            flow result = widen(in, view, value);
            return result == FLOW_NORMAL ? coerce(in, to, view, value) : result;
        }
    }
    if (tkind(in, to) == LUDO_TYPE_VIEW &&
        (value->kind == LUDO_VALUE_LIST || tkind(in, from) == LUDO_TYPE_ARRAY)) {
        lend(to, value);
        return FLOW_NORMAL;
    }
    if (to != 0 && from != to && tkind(in, to) == LUDO_TYPE_FALLIBLE &&
        tkind(in, from) != LUDO_TYPE_FALLIBLE) {
        return inject(in, to, from, value);
    }
    /* A Color where a Paint is expected is already one (ch6 4.3.8.1): a Paint
       is a colour's INT or, for a whole image stretched, that image's HANDLE. */
    size_t want = optional_depth(in, to);
    size_t have = optional_depth(in, from);
    /* Innermost layer first: the w-th wrap has the type of `to` with w - 1 of
       its outer ?s removed. */
    for (size_t w = want > have ? want - have : 0; w != 0; w--) {
        ludo_type_id layer = to;
        for (size_t i = 1; i < w; i++) {
            layer = type_at(in, layer)->inner;
        }
        ludo_value inner = *value;
        flow result = optional(in, layer, &inner, value);
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    return FLOW_NORMAL;
}

static flow eval_name(ludo_interp *in, ludo_node_id id, ludo_value *out) {
    const ludo_node_fact *fact = &in->facts[id];
    if (fact->ref == LUDO_REF_VARIANT) {
        return optional(in, fact->type, NULL, out); /* none */
    }
    if (fact->ref == LUDO_REF_DECL && kind_of(in, fact->target) == LUDO_AST_FN) {
        *out = (ludo_value){.kind = LUDO_VALUE_FN, .type = fact->type, .as.fn = fact->target};
        return FLOW_NORMAL;
    }
    return stop(in, LUDO_INTERP_UNCHECKED);
}

/* A name reached through a `use` runs with the module name before it: the
   checker resolved both to one declaration (ch4 3.4.1). */
static void mark_module(ludo_interp *in, ludo_node_id id) {
    if (kind_of(in, id) == LUDO_AST_MEMBER) {
        in->executed[first(in, id)] = true;
    }
}

/* A path under `$.` runs whole: the name at its end is what does something. */
static void mark_path(ludo_interp *in, ludo_node_id id) {
    while (kind_of(in, id) == LUDO_AST_MEMBER) {
        in->executed[id] = true;
        id = first(in, id);
    }
    in->executed[id] = true;
}

static bool is_range(const ludo_interp *in, ludo_type_id type) {
    return tkind(in, type) == LUDO_TYPE_RANGE || tkind(in, type) == LUDO_TYPE_REV_RANGE;
}

/* A write into a persist needs the mark after its name (ch5 4.1.4), and a
   writable view of one is taken through that mark (ch3 6.12), so a turn that
   never marks a persist leaves nothing of its own in it. */
static void note_mark(ludo_interp *in, const ludo_value *place) {
    for (store *it = in->stores; it != NULL; it = it->next) {
        if (place == &in->globals[it->decl]) {
            it->marked = true;
        }
    }
}

/* The place an expression names, without copying it: a binding, through a
   mark, a field, a component or an index. A ! parameter's slot holds a REF,
   followed to the caller's. An expression that names no place is evaluated,
   and its place is a cell of its own. */
static flow locate(ludo_interp *in, frame *f, ludo_node_id id, ludo_value **out) {
    in->executed[id] = true;
    ludo_ast_kind kind = kind_of(in, id);
    const ludo_node_fact *fact = &in->facts[id];
    ludo_node_id receiver = first(in, id);
    if (kind == LUDO_AST_MARK || kind == LUDO_AST_GROUP) {
        flow result = locate(in, f, receiver, out);
        if (kind == LUDO_AST_MARK && result == FLOW_NORMAL && in->into == &in->turn) {
            note_mark(in, *out);
        }
        return result;
    }
    if (kind == LUDO_AST_IDENT && fact->ref == LUDO_REF_LOCAL) {
        slot *s = find(f, fact->target);
        if (s == NULL) {
            return stop(in, LUDO_INTERP_UNCHECKED);
        }
        *out = s->value->kind == LUDO_VALUE_REF ? s->value->as.ref : s->value;
        return FLOW_NORMAL;
    }
    if (fact->ref == LUDO_REF_DECL && kind_of(in, fact->target) != LUDO_AST_FN) {
        mark_module(in, id);
        *out = &in->globals[fact->target];
        if (kind_of(in, fact->target) == LUDO_AST_CONST && (*out)->kind == LUDO_VALUE_UNIT) {
            return load_const(in, fact->target); /* one constant names a later one */
        }
        return FLOW_NORMAL;
    }
    if (kind == LUDO_AST_MEMBER &&
        (fact->ref == LUDO_REF_FIELD || fact->ref == LUDO_REF_COMPONENT) &&
        tkind(in, in->facts[receiver].type) != LUDO_TYPE_OPTIONAL) {
        flow result = locate(in, f, receiver, out);
        if (result != FLOW_NORMAL) {
            return result;
        }
        if ((*out)->kind != LUDO_VALUE_AGGREGATE || fact->index >= (*out)->count) {
            return stop(in, LUDO_INTERP_UNCHECKED);
        }
        *out = &(*out)->items[fact->index];
        return FLOW_NORMAL;
    }
    if (kind == LUDO_AST_BRACKET && !is_range(in, in->facts[first(in, next(in, receiver))].type)) {
        ludo_value *base = NULL;
        ludo_value index;
        in->executed[next(in, receiver)] = true;
        flow result = locate(in, f, receiver, &base);
        if (result == FLOW_NORMAL) {
            result = eval(in, f, first(in, next(in, receiver)), &index);
        }
        if (result != FLOW_NORMAL) {
            return result;
        }
        size_t count = base->count;
        const uint8_t *text = NULL;
        if (base->kind == LUDO_VALUE_STRING) {
            text = literal_bytes(in, base->as.node, &count);
            *out = items(in, 1);
            if (text == NULL || *out == NULL) {
                return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
            }
        }
        if (index.as.bits >= count) {
            return blame(in, id, out_of_bounds(in, index.as.bits, count)); /* ch3 6.11 */
        }
        if (text != NULL) { /* ch2 17.2.2: only read, so a cell of its own will do */
            **out = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U8), text[index.as.bits]);
        } else {
            *out = &base->items[index.as.bits];
        }
        return FLOW_NORMAL;
    }
    *out = items(in, 1);
    return *out != NULL ? eval(in, f, id, *out) : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
}

/* What a place holds, copied out of it. */
static flow eval_place(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_value *found = NULL;
    flow result = locate(in, f, id, &found);
    if (result != FLOW_NORMAL) {
        return result;
    }
    return copy(in, found, out) ? FLOW_NORMAL : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
}

/* id where a `to` is expected. A container lent as a view is read in place
   (ch3 6.1); anything else is a value, injected as ch2 9.11 has it. */
static flow eval_as(ludo_interp *in, frame *f, ludo_node_id id, ludo_type_id to, ludo_value *out) {
    ludo_type_id from = in->facts[id].type;
    ludo_type_id target = to;
    while (tkind(in, target) == LUDO_TYPE_OPTIONAL || tkind(in, target) == LUDO_TYPE_FALLIBLE) {
        target = type_at(in, target)->inner;
    }
    if (tkind(in, target) == LUDO_TYPE_VIEW &&
        (tkind(in, from) == LUDO_TYPE_ARRAY || tkind(in, from) == LUDO_TYPE_LIST)) {
        ludo_value *lender = NULL;
        flow result = locate(in, f, id, &lender);
        if (result != FLOW_NORMAL) {
            return result;
        }
        *out = *lender;
        lend(target, out);
        return coerce(in, to, target, out);
    }
    flow result = eval(in, f, id, out);
    return result == FLOW_NORMAL ? coerce(in, to, from, out) : result;
}

/* ch3 6.11: a slice shares its base's items, and faults unless a <= b <= len. */
static flow eval_slice(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id receiver = first(in, id);
    ludo_node_id index = next(in, receiver);
    ludo_value *base = NULL;
    ludo_value range;
    in->executed[index] = true;
    flow result = locate(in, f, receiver, &base);
    if (result == FLOW_NORMAL) {
        result = eval(in, f, first(in, index), &range);
    }
    if (result != FLOW_NORMAL) {
        return result;
    }
    ludo_value bytes = *base;
    if (base->kind == LUDO_VALUE_STRING) { /* ch2 17.2.2 */
        result = widen(in, in->facts[id].type, &bytes);
        if (result != FLOW_NORMAL) {
            return result;
        }
        base = &bytes;
    }
    uint64_t from = range.items[0].as.bits;
    uint64_t to = range.items[1].as.bits;
    if (from > to || to > base->count) {
        note_value(in, "from", from, false);
        note_value(in, "to", to, false);
        note_value(in, "length", base->count, false);
        return fault(in, LUDO_FAULT_OUT_OF_BOUNDS);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_VIEW,
                        .type = in->facts[id].type,
                        .count = (size_t)(to - from),
                        .items = from == to ? NULL : base->items + from};
    return FLOW_NORMAL;
}

/* ch2 2.9. A distinct type is its base's representation, renamed. */
static flow eval_cast(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id operand = first(in, id);
    ludo_value value;
    flow result = eval(in, f, operand, &value);
    if (result != FLOW_NORMAL) {
        return result;
    }
    ludo_type_id type = in->facts[id].type;
    ludo_type_kind from = tkind(in, base_of(in, in->facts[operand].type));
    ludo_type_kind to = tkind(in, base_of(in, type));
    *out = value;
    out->type = type;
    if (from == to || from == LUDO_TYPE_CHAR) {
        return FLOW_NORMAL;
    }
    uint64_t bits = 0;
    double converted = 0.0;
    double held = value.kind == LUDO_VALUE_FLOAT ? value.as.number : 0.0;
    /* Whether it lost information matters to a constant only (ch2 2.9.8). */
    (void)ludo_number_cast(from, to, value.kind == LUDO_VALUE_FLOAT ? 0 : value.as.bits, held,
                           &bits, &converted);
    *out =
        to == LUDO_TYPE_F32 || to == LUDO_TYPE_F64 ? number(type, converted) : integer(type, bits);
    return FLOW_NORMAL;
}

/* Evaluates the defaults of the fields a struct value did not write, each an
   expression typed by its field (ch1 5.3). Its UNIT items are the unwritten
   ones: no field's value is a UNIT. */
static flow fill_defaults(ludo_interp *in, ludo_node_id body, ludo_value *made) {
    size_t index = 0;
    for (ludo_node_id field = first(in, body); field != 0; field = next(in, field), index++) {
        ludo_node_id fallback = next(in, first(in, field));
        if (made[index].kind != LUDO_VALUE_UNIT) {
            continue;
        }
        if (fallback == 0) {
            return stop(in, LUDO_INTERP_BAD_ARGUMENT); /* ch2 9.6: no implicit zero */
        }
        frame f = {0};
        flow result = eval_as(in, &f, fallback, in->facts[field].type, &made[index]);
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    return FLOW_NORMAL;
}

/* ch2 17.6: bytes, which are N zeros, and a len of 0. */
static flow empty_text_buffer(ludo_interp *in, ludo_type_id type, ludo_value *out) {
    const ludo_type *t = type_at(in, type);
    ludo_value *fields = items(in, 2);
    ludo_value *bytes = t->length <= SIZE_MAX ? items(in, (size_t)t->length) : NULL;
    if (fields == NULL || (t->length != 0 && bytes == NULL)) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    for (uint64_t i = 0; i < t->length; i++) {
        bytes[i] = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U8), 0);
    }
    fields[0] = (ludo_value){
        .kind = LUDO_VALUE_AGGREGATE, .type = t->inner, .count = (size_t)t->length, .items = bytes};
    fields[1] = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_USIZE), 0);
    *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE, .type = type, .count = 2, .items = fields};
    return FLOW_NORMAL;
}

/* ch6 5.2.8: what a voice's literal left out leaves the voice alone. */
static void fill_voice_defaults(ludo_value *made) {
    static const ludo_facade_field zeros[] = {LUDO_FIELD_ATTACK,     LUDO_FIELD_DECAY,
                                              LUDO_FIELD_RELEASE,    LUDO_FIELD_PITCH_OFFSET,
                                              LUDO_FIELD_PITCH_TIME, LUDO_FIELD_DELAY};
    for (size_t i = 0; i < sizeof zeros / sizeof zeros[0]; i++) {
        if (made[zeros[i]].kind == LUDO_VALUE_UNIT) {
            made[zeros[i]] = ludo_value_f32(0.0f);
        }
    }
    if (made[LUDO_FIELD_SUSTAIN].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_SUSTAIN] = ludo_value_f32(1.0f);
    }
    if (made[LUDO_FIELD_LOOPING].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_LOOPING] = boolean(false);
    }
    if (made[LUDO_FIELD_FILTER].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_FILTER] = (ludo_value){.kind = LUDO_VALUE_AGGREGATE}; /* none */
    }
    if (made[LUDO_FIELD_HOLD].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_HOLD] = (ludo_value){.kind = LUDO_VALUE_AGGREGATE};
    }
    if (made[LUDO_FIELD_CUTOFF].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_CUTOFF] = ludo_value_f32(LUDO_DEFAULT_CUTOFF);
    }
    if (made[LUDO_FIELD_RESONANCE].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_RESONANCE] = ludo_value_f32(LUDO_DEFAULT_RESONANCE);
    }
}

/* ch6 4.2.9. */
static flow fill_camera_defaults(ludo_interp *in, ludo_value *made) {
    const ludo_camera whole = ludo_camera_identity(in->constants->canvas_size);
    if (made[LUDO_FIELD_POSITION].kind == LUDO_VALUE_UNIT &&
        !make_vec2(in, whole.position.x, whole.position.y, &made[LUDO_FIELD_POSITION])) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    if (made[LUDO_FIELD_ZOOM].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_ZOOM] = ludo_value_f32(whole.zoom);
    }
    if (made[LUDO_FIELD_ANGLE].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_ANGLE] = ludo_value_f32(whole.angle);
    }
    return FLOW_NORMAL;
}

/* ch6 4.5.8, 4.7.1, 4.7.3, 5.2.5, 5.2.8: what a facade's literal left out. */
static flow fill_facade_defaults(ludo_interp *in, ludo_facade_type type, ludo_value *made) {
    static const ludo_facade_field optionals[] = {LUDO_FIELD_FREQUENCY, LUDO_FIELD_AMPLITUDE,
                                                  LUDO_FIELD_PAN,       LUDO_FIELD_FILTER,
                                                  LUDO_FIELD_CUTOFF,    LUDO_FIELD_RESONANCE};
    static const ludo_facade_field centres[] = {LUDO_FIELD_ANCHOR, LUDO_FIELD_ROTATION_ANCHOR};
    if (type == LUDO_FACADE_VOICE_PATCH) {
        for (size_t i = 0; i < sizeof optionals / sizeof optionals[0]; i++) {
            if (made[optionals[i]].kind == LUDO_VALUE_UNIT) {
                made[optionals[i]] = (ludo_value){.kind = LUDO_VALUE_AGGREGATE}; /* none */
            }
        }
        return FLOW_NORMAL;
    }
    if (type == LUDO_FACADE_VOICE_DESC) {
        fill_voice_defaults(made);
        return FLOW_NORMAL;
    }
    if (type == LUDO_FACADE_CAMERA_DESC) {
        return fill_camera_defaults(in, made);
    }
    if (made[LUDO_FIELD_BLEND].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_BLEND] =
            (ludo_value){.kind = LUDO_VALUE_AGGREGATE, .tag = (uint32_t)LUDO_BLEND_ALPHA};
    }
    if (type != LUDO_FACADE_SPRITE_DESC && type != LUDO_FACADE_SPRITE_STROKE_DESC) {
        return FLOW_NORMAL;
    }
    for (size_t i = 0; i < sizeof centres / sizeof centres[0]; i++) {
        if (made[centres[i]].kind == LUDO_VALUE_UNIT &&
            !make_vec2(in, 0.5f, 0.5f, &made[centres[i]])) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
    }
    if (made[LUDO_FIELD_ANGLE].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_ANGLE] = ludo_value_f32(0.0f);
    }
    if (made[LUDO_FIELD_FLIP_HORIZONTAL].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_FLIP_HORIZONTAL] = boolean(false);
    }
    if (made[LUDO_FIELD_FLIP_VERTICAL].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_FLIP_VERTICAL] = boolean(false);
    }
    if (made[LUDO_FIELD_PAINT].kind == LUDO_VALUE_UNIT) {
        made[LUDO_FIELD_PAINT] = made[LUDO_FIELD_IMAGE]; /* its own image */
    }
    return FLOW_NORMAL;
}

/* ch3 5: a struct's named fields, or an array's items and its fill arm. Items
   are evaluated in the order written. */
static flow eval_aggregate(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_type_id type = in->facts[id].type;
    const ludo_type *t = type_at(in, type);
    ludo_node_id item = first(in, id);
    if (t->kind == LUDO_TYPE_TEXTBUF) {
        return empty_text_buffer(in, type, out);
    }
    if ((at(in, id)->flags & LUDO_AST_PREFIXED) != 0) {
        mark_path(in, item);
        item = next(in, item);
    }
    bool array = t->kind == LUDO_TYPE_ARRAY;
    bool facade = t->kind == LUDO_TYPE_FACADE;
    ludo_node_id body = array || facade ? 0 : child_of_kind(in, t->decl, LUDO_AST_STRUCT);
    uint64_t total = array ? t->length : facade ? LUDO_FIELD_COUNT : 0;
    for (ludo_node_id it = first(in, body); it != 0; it = next(in, it)) {
        total++;
    }
    ludo_value *made = total > SIZE_MAX ? NULL : items(in, (size_t)total);
    if (total != 0 && made == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    size_t index = 0;
    for (; item != 0; item = next(in, item)) {
        in->executed[item] = true;
        flow result;
        if (kind_of(in, item) == LUDO_AST_NAMED_ITEM) {
            const ludo_node_fact *fact = &in->facts[item];
            result = eval_as(in, f, first(in, item), fact->type, &made[fact->index]);
        } else if (kind_of(in, item) == LUDO_AST_KEYED_ITEM) {
            /* ch3 5.10.1: the value is evaluated once, whatever it fills. */
            ludo_value fill;
            in->executed[first(in, item)] = true;
            result = eval_as(in, f, next(in, first(in, item)), t->inner, &fill);
            for (; result == FLOW_NORMAL && index < total; index++) {
                if (!copy(in, &fill, &made[index])) {
                    result = stop(in, LUDO_INTERP_OUT_OF_MEMORY);
                }
            }
        } else {
            result = eval_as(in, f, item, t->inner, &made[index]);
            index++;
        }
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    *out = (ludo_value){
        .kind = LUDO_VALUE_AGGREGATE, .type = type, .count = (size_t)total, .items = made};
    return array    ? FLOW_NORMAL
           : facade ? fill_facade_defaults(in, t->facade, made)
                    : fill_defaults(in, body, made);
}

/* A view, or a value that may hold one: what a call's first argument lends. */
static bool carries_view(const ludo_interp *in, ludo_type_id id) {
    const ludo_type *t = type_at(in, id);
    if (t->kind == LUDO_TYPE_GROUP) {
        for (size_t i = 0; i < t->param_count; i++) {
            if (carries_view(in, t->params[i])) {
                return true;
            }
        }
        return false;
    }
    while (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE) {
        t = type_at(in, t->inner);
    }
    return t->kind == LUDO_TYPE_VIEW || t->kind == LUDO_TYPE_CHARS ||
           (t->kind == LUDO_TYPE_FACADE && t->facade == LUDO_FACADE_TEXT_DESC);
}

/* A call's arguments as written: `a.f(b)` that means f(a, b) has its receiver
   first (ch2 13.1). */
typedef struct arguments {
    ludo_node_id receiver; /* or 0 */
    ludo_node_id rest;
} arguments;

static ludo_node_id first_argument(arguments args) {
    return args.receiver != 0 ? args.receiver : args.rest;
}

static ludo_node_id next_argument(const ludo_interp *in, arguments args, ludo_node_id it) {
    return it == args.receiver ? args.rest : next(in, it);
}

/* params: the parameters, a variant whose payload types stand for them, or 0
   where the arguments are taken as they are. lends: the call returns a view
   derived from its first argument (ch3 6.5), so that one is not copied. */
static flow eval_args(ludo_interp *in, frame *f, arguments written, ludo_node_id params, bool lends,
                      ludo_value **args, size_t *count) {
    size_t n = 0;
    for (ludo_node_id it = first_argument(written); it != 0; it = next_argument(in, written, it)) {
        n++;
    }
    *count = n;
    *args = n == 0 ? NULL : items(in, n);
    if (n != 0 && *args == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    ludo_node_id param = first(in, params);
    size_t i = 0;
    for (ludo_node_id it = first_argument(written); it != 0;
         it = next_argument(in, written, it), i++) {
        ludo_value *arg = &(*args)[i];
        ludo_type_id want = param != 0 ? in->facts[param].type : in->facts[it].type;
        bool by_place = param != 0 && kind_of(in, first(in, param)) == LUDO_AST_MUTABLE_TYPE;
        flow result;
        if (by_place || (lends && i == 0 && !carries_view(in, want))) {
            /* ch1 7.10: the caller's marked place, written in place. */
            ludo_value *target = NULL;
            if (tkind(in, want) == LUDO_TYPE_VIEW) {
                target = items(in, 1);
                result = target != NULL ? eval_as(in, f, it, want, target)
                                        : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
            } else {
                result = locate(in, f, it, &target);
            }
            if (result == FLOW_NORMAL && by_place) {
                *arg = ludo_value_ref(target);
            } else if (result == FLOW_NORMAL) {
                *arg = *target;
                result = coerce(in, want, in->facts[it].type, arg);
            }
        } else {
            result = eval_as(in, f, it, want, arg);
        }
        if (result != FLOW_NORMAL) {
            return result;
        }
        param = param != 0 ? next(in, param) : 0;
    }
    return FLOW_NORMAL;
}

/* A type as the running instance sees it. */
static ludo_type_id concrete(ludo_interp *in, const frame *f, ludo_type_id type) {
    return ludo_instance_type(&in->instances, type, f->generics, f->type_args);
}

/* The impl discharging a constraint for this instance's arguments. */
static const ludo_impl *find_impl(ludo_interp *in, const frame *f, ludo_node_id constraint) {
    return ludo_instance_impl(&in->instances, constraint, f->generics, f->type_args);
}

/* ch2 5.5.1, 6.3: a constraint member resolves to the discharging fn of the
   impl for this instance's arguments. */
static ludo_node_id dispatch(ludo_interp *in, const frame *f, const ludo_node_fact *fact) {
    const ludo_impl *impl = find_impl(in, f, fact->target);
    return impl != NULL && fact->index < impl->member_count ? impl->discharge[fact->index] : 0;
}

/* The type arguments a call to a generic passes, from its instance. */
static const ludo_type_id *instance_args(ludo_interp *in, const frame *f, ludo_node_id call_node) {
    uint32_t instance = in->facts[call_node].instance;
    if (instance == 0) {
        return NULL;
    }
    const ludo_instance *entry = &in->program->instances[instance - 1];
    ludo_type_id *args = ludo_arena_alloc(in->into, (entry->arg_count + 1) * sizeof *args);
    if (args != NULL) {
        for (size_t i = 0; i < entry->arg_count; i++) {
            args[i] = concrete(in, f, entry->args[i]);
        }
    }
    return in->instances.failed ? NULL : args;
}

static const uint8_t *bytes_of(ludo_interp *in, const ludo_value *text, size_t *count);

/* $.assert and $.panic (ch6 12.2): the report carries the message, and an
   assert's its condition too (ch5 6.5.1). */
static flow declare_bug(ludo_interp *in, ludo_node_id args_node, const ludo_value *args,
                        size_t count, ludo_value *out) {
    *out = unit();
    if (count == 2 && args[0].as.boolean) {
        return FLOW_NORMAL;
    }
    const ludo_value *message = &args[count - 1];
    if (message->kind == LUDO_VALUE_STRING) {
        in->fault.message = message->as.node;
    } else {
        size_t length = 0;
        const uint8_t *bytes = bytes_of(in, message, &length);
        if (bytes == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        ludo_fault_keep_text(&in->fault, bytes, length);
    }
    flow result = fault(in, count == 2 ? LUDO_FAULT_ASSERT : LUDO_FAULT_PANIC);
    return count == 2 ? blame(in, args_node, result) : result;
}

/* A fallible call's value: its success, or this variant of its error set. */
static flow outcome_of(ludo_interp *in, ludo_type_id type, bool failed, uint32_t variant,
                       ludo_value success, ludo_value *out) {
    ludo_value *payload = items(in, 1);
    if (payload == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    payload[0] = success;
    if (failed) {
        payload[0] = (ludo_value){
            .kind = LUDO_VALUE_AGGREGATE, .type = type_at(in, type)->error, .tag = variant};
    }
    *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                        .type = type,
                        .tag = failed ? 1u : 0u,
                        .count = 1,
                        .items = payload};
    return FLOW_NORMAL;
}

/* The same for an error set whose variant 0 is all that the call makes: ch6 8.4.1's oversize,
   ch3 9.6.3's one. */
static flow outcome(ludo_interp *in, ludo_type_id type, bool failed, ludo_value success,
                    ludo_value *out) {
    return outcome_of(in, type, failed, 0, success, out);
}

static flow file_outcome(ludo_interp *in, ludo_type_id type, ludo_file_status status,
                         ludo_value success, ludo_value *out) {
    const bool failed = status != LUDO_FILE_OK;
    return outcome_of(in, type, failed, failed ? ludo_file_error_of(status) : 0u, success, out);
}

/* Room for `more` items beyond the live ones (ch3 11.7), or false. The items
   move, so a view of them never sees what a later push writes. */
static bool grow(ludo_interp *in, ludo_value *list, uint64_t more) {
    if (more > SIZE_MAX - list->count) {
        return false;
    }
    size_t needed = list->count + (size_t)more;
    if (needed <= list->as.bits) {
        return true;
    }
    size_t doubled = list->count > SIZE_MAX / 2 ? needed : list->count * 2;
    size_t capacity = doubled > needed ? doubled : needed;
    ludo_value *made = items(in, capacity);
    if (made == NULL) {
        return false;
    }
    if (list->count != 0) {
        memcpy(made, list->items, list->count * sizeof *made);
    }
    list->items = made;
    list->as.bits = capacity;
    return true;
}

/* Whether the host has memory for the allocating call that starts here. */
static bool granted(ludo_interp *in) {
    return ++in->allocations != in->constants->failing_allocation;
}

/* ch3 11.6, 11.7, 11.13. swap_remove takes an index and faults outside the
   list; truncate takes a bound, and one past the end cuts nothing; push and
   reserve allocate, so a failure is a value. */
static flow eval_list_method(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id callee = first(in, id);
    ludo_node_id argument = next(in, callee);
    ludo_node_id receiver = first(in, callee);
    ludo_list_method method = (ludo_list_method)in->facts[callee].index;
    ludo_value *list = NULL;
    ludo_value value;
    flow result = locate(in, f, receiver, &list);
    if (result == FLOW_NORMAL) {
        result =
            method == LUDO_LIST_PUSH
                ? eval_as(in, f, argument, type_at(in, in->facts[receiver].type)->inner, &value)
                : eval(in, f, argument, &value);
    }
    if (result != FLOW_NORMAL) {
        return result;
    }
    *out = unit();
    if (method == LUDO_LIST_PUSH || method == LUDO_LIST_RESERVE) {
        bool fits = granted(in) && grow(in, list, method == LUDO_LIST_PUSH ? 1 : value.as.bits);
        if (fits && method == LUDO_LIST_PUSH) {
            list->items[list->count++] = value;
        }
        return outcome(in, in->facts[id].type, !fits, unit(), out);
    }
    if (method == LUDO_LIST_TRUNCATE) {
        list->count = value.as.bits < list->count ? (size_t)value.as.bits : list->count;
        return FLOW_NORMAL;
    }
    if (value.as.bits >= list->count) {
        return out_of_bounds(in, value.as.bits, list->count);
    }
    /* Copied, so that no value outside a List shares its elements' memory: a
       persist's own ends when settle moves it. */
    if (!copy(in, &list->items[value.as.bits], out)) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    list->items[value.as.bits] = list->items[--list->count];
    return FLOW_NORMAL;
}

/* List.from(allocator, { ... }). In a persist initialiser it is the List, and a
   heap that cannot hold the items is the one allocation failure that is a
   fault; it is the declaration's (ch5 4.6.1). Anywhere else it is fallible
   (ch3 11.6). */
static flow eval_list_from(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id allocator = next(in, first(in, id));
    ludo_node_id literal = next(in, allocator);
    ludo_type_id type = in->facts[literal].type;
    bool fallible = tkind(in, in->facts[id].type) == LUDO_TYPE_FALLIBLE;
    size_t count = 0;
    in->executed[allocator] = true;
    in->executed[literal] = true;
    if (in->facts[allocator].ref != LUDO_REF_HEAP) {
        ludo_value *arena = NULL;
        flow result = locate(in, f, allocator, &arena);
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    for (ludo_node_id it = first(in, literal); it != 0; it = next(in, it)) {
        count++;
    }
    bool fits = granted(in);
    ludo_value *made = fits ? items(in, count) : NULL;
    if (!fits || (count != 0 && made == NULL)) {
        if (fallible) {
            return outcome(in, in->facts[id].type, true, unit(), out);
        }
        in->fault.node = in->persist;
        return fault(in, LUDO_FAULT_ALLOCATION);
    }
    size_t i = 0;
    for (ludo_node_id it = first(in, literal); it != 0; it = next(in, it), i++) {
        flow result = eval_as(in, f, it, type_at(in, type)->inner, &made[i]);
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    ludo_value list = {
        .kind = LUDO_VALUE_LIST, .type = type, .count = count, .items = made, .as.bits = count};
    *out = list;
    return fallible ? outcome(in, in->facts[id].type, false, list, out) : FLOW_NORMAL;
}

/* ---- Text (ch2 17) ------------------------------------------------------------- */

/* The bytes of a string or a []u8, gathered. NULL when there is no memory. */
static const uint8_t *bytes_of(ludo_interp *in, const ludo_value *text, size_t *count) {
    if (text->kind == LUDO_VALUE_STRING) {
        return literal_bytes(in, text->as.node, count);
    }
    uint8_t *bytes = ludo_arena_alloc(in->into, text->count + 1);
    *count = bytes != NULL ? text->count : 0;
    for (size_t i = 0; i < *count; i++) {
        bytes[i] = (uint8_t)text->items[i].as.bits;
    }
    return bytes;
}

/* ch2 17.5.1: one hole's value. */
static bool add_value(ludo_interp *in, ludo_text_builder *b, ludo_type_id type,
                      const ludo_value *value) {
    if (value->kind == LUDO_VALUE_BOOL || value->kind == LUDO_VALUE_INT ||
        value->kind == LUDO_VALUE_FLOAT) {
        const uint64_t bits = value->kind == LUDO_VALUE_BOOL  ? (value->as.boolean ? 1 : 0)
                              : value->kind == LUDO_VALUE_INT ? value->as.bits
                                                              : 0;
        return ludo_text_add_value(b, tkind(in, base_of(in, type)), bits,
                                   value->kind == LUDO_VALUE_FLOAT ? value->as.number : 0.0);
    }
    size_t count = 0;
    const uint8_t *bytes = bytes_of(in, value, &count);
    return bytes != NULL && ludo_text_add_text(b, bytes, count);
}

/* Writes what fits of text at the start of a place's items; how much did. */
static size_t write_text(ludo_value *to, size_t room, const uint8_t *text, size_t count) {
    size_t fits = ludo_text_fit(text, count, room);
    for (size_t i = 0; i < fits; i++) {
        to[i] = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U8), text[i]);
    }
    return fits;
}

/* format(dst!, "...", ...) (ch2 17.5). Every hole is read before a byte is
   written, so a hole may read the buffer. */
static flow eval_format(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id dst = next(in, first(in, id));
    ludo_node_id literal = next(in, dst);
    ludo_value *to = NULL;
    size_t length = 0;
    size_t from = 0;
    ludo_text_builder made = {.arena = in->into};
    in->executed[literal] = true;
    flow result = locate(in, f, dst, &to);
    if (result != FLOW_NORMAL) {
        return result;
    }
    const uint8_t *text = literal_bytes(in, literal, &length);
    bool ok = text != NULL;
    for (ludo_node_id it = next(in, literal); ok && it != 0; it = next(in, it)) {
        ludo_value value;
        size_t hole = from;
        (void)ludo_format_hole(text, length, &hole); /* the checker counted them */
        result = eval(in, f, it, &value);
        if (result != FLOW_NORMAL) {
            return result;
        }
        ok = ludo_text_add(&made, text + from, hole - from) &&
             add_value(in, &made, in->facts[it].type, &value);
        from = hole + 2;
    }
    if (!ok || !ludo_text_add(&made, text + from, length - from)) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_VIEW,
                        .type = in->facts[id].type,
                        .count = write_text(to->items, to->count, made.bytes, made.count),
                        .items = to->items};
    return FLOW_NORMAL;
}

/* text.chars() (ch2 17.7), decoded whole: no write can reach the text while
   the result lives (ch3 6.7). */
static flow eval_chars(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_value text;
    size_t length = 0;
    flow result = eval(in, f, first(in, first(in, id)), &text);
    if (result != FLOW_NORMAL) {
        return result;
    }
    const uint8_t *bytes = bytes_of(in, &text, &length);
    ludo_value *made = items(in, length);
    if (bytes == NULL || (length != 0 && made == NULL)) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    size_t count = 0;
    for (size_t at_byte = 0; at_byte < length; count++) {
        made[count] =
            integer(LUDO_TYPE_ID_OF(LUDO_TYPE_CHAR), ludo_utf8_decode(bytes, length, &at_byte));
    }
    *out = (ludo_value){
        .kind = LUDO_VALUE_VIEW, .type = in->facts[id].type, .count = count, .items = made};
    return FLOW_NORMAL;
}

/* ch2 17.6, 17.6.1: a buffer is its bytes and its len (empty_text_buffer). */
static flow eval_text_method(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id callee = first(in, id);
    ludo_value *buffer = NULL;
    ludo_value text;
    flow result = locate(in, f, first(in, callee), &buffer);
    *out = unit();
    if (result != FLOW_NORMAL) {
        return result;
    }
    ludo_value *len = &buffer->items[1];
    if (in->facts[callee].index == LUDO_TEXT_VIEW) {
        *out = (ludo_value){.kind = LUDO_VALUE_VIEW,
                            .type = in->facts[id].type,
                            .count = (size_t)len->as.bits,
                            .items = buffer->items[0].items};
        return FLOW_NORMAL;
    }
    if (in->facts[callee].index == LUDO_TEXT_CLEAR) {
        len->as.bits = 0;
        return FLOW_NORMAL;
    }
    size_t count = 0;
    size_t used = (size_t)len->as.bits;
    result = eval(in, f, next(in, callee), &text);
    if (result != FLOW_NORMAL) {
        return result;
    }
    const uint8_t *bytes = bytes_of(in, &text, &count);
    if (bytes == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    ludo_value *to = &buffer->items[0];
    if (to->count != 0) {
        len->as.bits += write_text(to->items + used, to->count - used, bytes, count);
    }
    return FLOW_NORMAL;
}

/* ---- The host (ch6) -------------------------------------------------------------- */

static ludo_vec2 host_vec2(const ludo_value *value) {
    return (ludo_vec2){(float)value->items[0].as.number, (float)value->items[1].as.number};
}

/* A Color is its four channels, r lowest. */
static ludo_value make_color(ludo_type_id type, uint64_t r, uint64_t g, uint64_t b, uint64_t a) {
    return integer(type, r | (g << 8u) | (b << 16u) | (a << 24u));
}

static ludo_paint host_paint(const ludo_value *value) {
    if (value->kind == LUDO_VALUE_HANDLE) {
        return (ludo_paint){
            .kind = LUDO_PAINT_TEXTURE,
            .texture = {.image = value->as.handle, .mapping = LUDO_MAPPING_STRETCH}};
    }
    uint64_t bits = value->as.bits;
    return (ludo_paint){.kind = LUDO_PAINT_COLOR,
                        .color = {.r = (uint8_t)(bits & 0xFFu),
                                  .g = (uint8_t)((bits >> 8u) & 0xFFu),
                                  .b = (uint8_t)((bits >> 16u) & 0xFFu),
                                  .a = (uint8_t)((bits >> 24u) & 0xFFu)}};
}

/* The facades' closed enums are numbered as the host's are. */
static ludo_blend host_blend(const ludo_value *fields) {
    return (ludo_blend)fields[LUDO_FIELD_BLEND].tag;
}

static float host_float(const ludo_value *fields, ludo_facade_field field) {
    return (float)fields[field].as.number;
}

static flow host_text(ludo_interp *in, const ludo_value *fields, ludo_text_desc *out) {
    const uint8_t *text = bytes_of(in, &fields[LUDO_FIELD_TEXT], &out->text_len);
    if (text == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    out->text = text;
    out->font = fields[LUDO_FIELD_FONT].as.handle;
    out->font_size = host_float(fields, LUDO_FIELD_FONT_SIZE);
    out->position = host_vec2(&fields[LUDO_FIELD_POSITION]);
    out->anchor = host_vec2(&fields[LUDO_FIELD_ANCHOR]);
    out->paint = host_paint(&fields[LUDO_FIELD_PAINT]);
    out->blend = host_blend(fields);
    return FLOW_NORMAL;
}

static flow set_camera(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_target_view *view = ludo_target_of(&in->targets, target);
    ludo_camera camera = {.position = host_vec2(&fields[LUDO_FIELD_POSITION]),
                          .zoom = host_float(fields, LUDO_FIELD_ZOOM),
                          .angle = host_float(fields, LUDO_FIELD_ANGLE)};
    if (ludo_camera_is_centred(in->program, in->host_call)) {
        camera.position = ludo_camera_identity(view->size).position;
    }
    const char *problem = ludo_camera_problem(&camera);
    if (problem != NULL) {
        return refuse(in, problem);
    }
    view->camera = camera;
    in->host->set_camera(in->host->context, target, &camera);
    return FLOW_NORMAL;
}

static void fill_rect(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_rect_desc desc = {.position = host_vec2(&fields[LUDO_FIELD_POSITION]),
                           .size = host_vec2(&fields[LUDO_FIELD_SIZE]),
                           .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
                           .blend = host_blend(fields)};
    in->host->fill_rect(in->host->context, target, &desc);
}

static void fill_ellipse(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_ellipse_desc desc = {.position = host_vec2(&fields[LUDO_FIELD_POSITION]),
                              .size = host_vec2(&fields[LUDO_FIELD_SIZE]),
                              .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
                              .blend = host_blend(fields)};
    in->host->fill_ellipse(in->host->context, target, &desc);
}

static void stroke_rect(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_rect_stroke_desc desc = {.position = host_vec2(&fields[LUDO_FIELD_POSITION]),
                                  .size = host_vec2(&fields[LUDO_FIELD_SIZE]),
                                  .thickness = host_float(fields, LUDO_FIELD_THICKNESS),
                                  .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
                                  .blend = host_blend(fields)};
    in->host->stroke_rect(in->host->context, target, &desc);
}

static void stroke_line(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_line_desc desc = {.point_a = host_vec2(&fields[LUDO_FIELD_POINT_A]),
                           .point_b = host_vec2(&fields[LUDO_FIELD_POINT_B]),
                           .thickness = host_float(fields, LUDO_FIELD_THICKNESS),
                           .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
                           .blend = host_blend(fields)};
    in->host->stroke_line(in->host->context, target, &desc);
}

static void stroke_ellipse(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_ellipse_stroke_desc desc = {.position = host_vec2(&fields[LUDO_FIELD_POSITION]),
                                     .size = host_vec2(&fields[LUDO_FIELD_SIZE]),
                                     .thickness = host_float(fields, LUDO_FIELD_THICKNESS),
                                     .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
                                     .blend = host_blend(fields)};
    in->host->stroke_ellipse(in->host->context, target, &desc);
}

static void fill_triangle(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_triangle_desc desc = {.point_a = host_vec2(&fields[LUDO_FIELD_POINT_A]),
                               .point_b = host_vec2(&fields[LUDO_FIELD_POINT_B]),
                               .point_c = host_vec2(&fields[LUDO_FIELD_POINT_C]),
                               .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
                               .blend = host_blend(fields)};
    in->host->fill_triangle(in->host->context, target, &desc);
}

static void stroke_triangle(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    ludo_triangle_stroke_desc desc = {.point_a = host_vec2(&fields[LUDO_FIELD_POINT_A]),
                                      .point_b = host_vec2(&fields[LUDO_FIELD_POINT_B]),
                                      .point_c = host_vec2(&fields[LUDO_FIELD_POINT_C]),
                                      .thickness = host_float(fields, LUDO_FIELD_THICKNESS),
                                      .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
                                      .blend = host_blend(fields)};
    in->host->stroke_triangle(in->host->context, target, &desc);
}

static ludo_sprite_desc host_sprite(const ludo_value *fields) {
    return (ludo_sprite_desc){
        .image = fields[LUDO_FIELD_IMAGE].as.handle,
        .position = host_vec2(&fields[LUDO_FIELD_POSITION]),
        .size = host_vec2(&fields[LUDO_FIELD_SIZE]),
        .anchor = host_vec2(&fields[LUDO_FIELD_ANCHOR]),
        .rotation_anchor = host_vec2(&fields[LUDO_FIELD_ROTATION_ANCHOR]),
        .angle = host_float(fields, LUDO_FIELD_ANGLE),
        .flip_horizontal = fields[LUDO_FIELD_FLIP_HORIZONTAL].as.boolean,
        .flip_vertical = fields[LUDO_FIELD_FLIP_VERTICAL].as.boolean,
        .paint = host_paint(&fields[LUDO_FIELD_PAINT]),
        .blend = host_blend(fields),
    };
}

/* ---- Pixel images (ch6 4.9.3) */

static own_pixels *own_pixels_of(ludo_interp *in, ludo_image_id image) {
    for (size_t i = 0; i < in->own_count; i++) {
        if (in->own[i].image == image) {
            return &in->own[i];
        }
    }
    return NULL;
}

/* What the program wrote, for the host to have. */
static void give_back(const own_pixels *it) {
    for (size_t i = 0; it->lent && it->image != LUDO_HANDLE_NONE && i < it->count; i++) {
        it->memory[i] = (uint32_t)it->items[i].as.bits;
    }
}

/* At the end of top level or of a frame. A view of top level's stays, to be looked at. */
static void give_all_back(ludo_interp *in) {
    for (size_t i = 0; i < in->own_count; i++) {
        give_back(&in->own[i]);
        in->own[i].lent = in->own[i].drawn = false;
    }
    if (in->frames == 0) {
        in->own_at_top = in->own_count;
    }
    in->own_count = in->own_at_top;
}

/* The host takes the pixels at the first drawing call of the frame (ch6 4.9.5). */
static void show_own_pixels(ludo_interp *in, ludo_image_id image) {
    if (in->own_count == 0) {
        return;
    }
    own_pixels *it = own_pixels_of(in, in->host->image_behind(in->host->context, image));
    if (it != NULL && !it->drawn) {
        give_back(it);
        it->drawn = true;
    }
}

/* All that were lent of one image are the same items, as they are the same memory in compiled
   code. */
static flow get_pixels(ludo_interp *in, ludo_image_id image, ludo_type_id type, ludo_value *out) {
    const ludo_host *host = in->host;
    uint32_t *memory = host->get_pixels(host->context, image);
    if (memory == NULL) {
        return refuse(in, ludo_pixels_none_to_write);
    }
    const ludo_vec2 size = host->image_size(host->context, image);
    own_pixels *it = own_pixels_of(in, image);
    if (it == NULL) {
        own_pixels made = {
            .image = image, .count = (size_t)size.x * (size_t)size.y, .memory = memory};
        own_pixels *own =
            ludo_arena_grow(&in->arena, in->own, in->own_count, &in->own_capacity, sizeof *own);
        made.items = items(in, made.count);
        if (own == NULL || made.items == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        for (size_t i = 0; i < made.count; i++) {
            made.items[i] = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U32), memory[i]);
        }
        in->own = own;
        it = &own[in->own_count++];
        *it = made;
    }
    it->lent = true;
    *out =
        (ludo_value){.kind = LUDO_VALUE_VIEW, .type = type, .count = it->count, .items = it->items};
    return FLOW_NORMAL;
}

/* The host has other memory for the image now. What was lent stays, and nothing looks at it. */
static void forget_own_pixels(ludo_interp *in, ludo_image_id image) {
    own_pixels *it = own_pixels_of(in, image);
    if (it != NULL) {
        it->image = LUDO_HANDLE_NONE;
    }
}

/* ch6 4.9.15. */
static flow resize_image(ludo_interp *in, ludo_image_id image, ludo_vec2 size, ludo_value *out) {
    const char *problem = NULL;
    if (!ludo_pixels_resize(in->host, in->constants, &in->arena, image, size, &problem)) {
        return problem != NULL ? refuse(in, problem) : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    forget_own_pixels(in, image);
    *out = unit();
    return FLOW_NORMAL;
}

/* ch6 4.9.16. */
static flow decode_image(ludo_interp *in, ludo_image_id image, const ludo_value *from,
                         ludo_type_id type, ludo_value *out) {
    size_t length = 0;
    const uint8_t *bytes = bytes_of(in, from, &length);
    if (bytes == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    const ludo_decode_status status =
        in->host->decode_image(in->host->context, image, bytes, length);
    if (status == LUDO_DECODE_NO_PIXEL_IMAGE) {
        return refuse(in, ludo_pixels_none_to_decode_into);
    }
    const bool failed = status != LUDO_DECODE_OK;
    if (!failed) {
        forget_own_pixels(in, image);
    }
    return outcome_of(in, type, failed, failed ? ludo_decode_error_of(status) : 0u, unit(), out);
}

static flow fill_sprite(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    const ludo_sprite_desc desc = host_sprite(fields);
    if (in->host->draws_itself(in->host->context, target, desc.image)) {
        return refuse(in, ludo_target_into_itself);
    }
    show_own_pixels(in, desc.image);
    in->host->fill_sprite(in->host->context, target, &desc);
    return FLOW_NORMAL;
}

static flow stroke_sprite(ludo_interp *in, ludo_target_id target, const ludo_value *fields) {
    const ludo_sprite_stroke_desc desc = {.sprite = host_sprite(fields),
                                          .thickness = host_float(fields, LUDO_FIELD_THICKNESS)};
    if (in->host->draws_itself(in->host->context, target, desc.sprite.image)) {
        return refuse(in, ludo_target_into_itself);
    }
    show_own_pixels(in, desc.sprite.image);
    in->host->stroke_sprite(in->host->context, target, &desc);
    return FLOW_NORMAL;
}

/* ch6 4.9.3.1, 4.12.2. */
static flow make_image(ludo_interp *in, ludo_made_kind kind, ludo_vec2 size, ludo_type_id type,
                       ludo_value *out) {
    const char *problem = NULL;
    const ludo_image_id made = ludo_made_image(in->host, in->constants, &in->arena, kind,
                                               in->input != NULL, size, &problem);
    if (problem != NULL) {
        return refuse(in, problem);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_HANDLE, .type = type, .as.handle = made};
    return made != LUDO_HANDLE_NONE ? FLOW_NORMAL : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
}

/* ch6 4.12.3. */
static flow draw_into(ludo_interp *in, ludo_image_id image, ludo_type_id type, ludo_value *out) {
    const ludo_host *host = in->host;
    const ludo_target_id target = host->draw_into(host->context, image);
    if (target == LUDO_HANDLE_NONE) {
        return refuse(in, ludo_target_none_behind);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_HANDLE, .type = type, .as.handle = target};
    return ludo_targets_add(&in->targets, &in->arena, target,
                            host->image_size(host->context, image))
               ? FLOW_NORMAL
               : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
}

/* ch6 4.8.3, as a value of the facade's struct. */
static flow measured(ludo_interp *in, ludo_type_id type, const ludo_text_metrics *metrics,
                     ludo_value *out) {
    ludo_value *made = items(in, LUDO_FIELD_COUNT);
    ludo_value *bounds = items(in, LUDO_FIELD_COUNT);
    if (made == NULL || bounds == NULL ||
        !make_vec2(in, metrics->bounds.position.x, metrics->bounds.position.y,
                   &bounds[LUDO_FIELD_POSITION]) ||
        !make_vec2(in, metrics->bounds.size.x, metrics->bounds.size.y, &bounds[LUDO_FIELD_SIZE])) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    made[LUDO_FIELD_ADVANCE] = ludo_value_f32(metrics->advance);
    made[LUDO_FIELD_BOUNDS] =
        (ludo_value){.kind = LUDO_VALUE_AGGREGATE, .count = LUDO_FIELD_COUNT, .items = bounds};
    *out = (ludo_value){
        .kind = LUDO_VALUE_AGGREGATE, .type = type, .count = LUDO_FIELD_COUNT, .items = made};
    return FLOW_NORMAL;
}

static flow slice_image(ludo_interp *in, const ludo_value *args, ludo_type_id type,
                        ludo_value *out) {
    const ludo_host *host = in->host;
    const ludo_rect region = {.position = host_vec2(&args[1].items[LUDO_FIELD_POSITION]),
                              .size = host_vec2(&args[1].items[LUDO_FIELD_SIZE])};
    const ludo_vec2 image = host->image_size(host->context, args[0].as.handle);
    if (!ludo_slice_fits(image, &region)) {
        return refuse(in, ludo_slice_problem(&in->arena, image, &region));
    }
    *out = (ludo_value){.kind = LUDO_VALUE_HANDLE,
                        .type = type,
                        .as.handle = host->slice_image(host->context, args[0].as.handle, &region)};
    return out->as.handle != LUDO_HANDLE_NONE ? FLOW_NORMAL : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
}

/* ch6 4.9.13. */
static flow read_pixels(ludo_interp *in, ludo_image_id image, ludo_type_id type, ludo_value *out) {
    ludo_pixels found;
    const char *problem = NULL;
    const own_pixels *own = own_pixels_of(in, in->host->image_behind(in->host->context, image));
    if (own != NULL) {
        give_back(own);
    }
    if (!ludo_pixels_read(in->host, in->into, image, &found, &problem)) {
        return problem != NULL ? refuse(in, problem) : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    ludo_value *made = items(in, found.count);
    if (made == NULL && found.count != 0) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    for (size_t i = 0; i < found.count; i++) {
        made[i] = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U32), found.items[i]);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_VIEW, .type = type, .count = found.count, .items = made};
    return FLOW_NORMAL;
}

/* Whether a ?FilterType is there, and which it is. */
static bool filter_of(const ludo_value *fields, ludo_filter_type *out) {
    const ludo_value *filter = &fields[LUDO_FIELD_FILTER];
    const bool there = filter->tag == 1;
    *out = there ? (ludo_filter_type)filter->items[0].tag : LUDO_FILTER_LOWPASS;
    return there;
}

/* A ?f32: whether it is there, and its number. */
static bool present(const ludo_value *fields, ludo_facade_field field, float *number_out) {
    bool there = fields[field].tag == 1;
    *number_out = there ? (float)fields[field].items[0].as.number : 0.0f;
    return there;
}

static flow play(ludo_interp *in, const ludo_value *fields, ludo_type_id type, ludo_value *out) {
    ludo_voice_desc desc = {
        .waveform = (ludo_waveform)fields[LUDO_FIELD_WAVEFORM].tag,
        .frequency = host_float(fields, LUDO_FIELD_FREQUENCY),
        .amplitude = host_float(fields, LUDO_FIELD_AMPLITUDE),
        .pan = host_float(fields, LUDO_FIELD_PAN),
        .amplitude_envelope = {.attack = host_float(fields, LUDO_FIELD_ATTACK),
                               .decay = host_float(fields, LUDO_FIELD_DECAY),
                               .sustain = host_float(fields, LUDO_FIELD_SUSTAIN),
                               .release = host_float(fields, LUDO_FIELD_RELEASE)},
        .pitch_envelope = {.start_offset = host_float(fields, LUDO_FIELD_PITCH_OFFSET),
                           .time = host_float(fields, LUDO_FIELD_PITCH_TIME)},
        .looping = fields[LUDO_FIELD_LOOPING].as.boolean,
        .cutoff = host_float(fields, LUDO_FIELD_CUTOFF),
        .resonance = host_float(fields, LUDO_FIELD_RESONANCE),
        .delay = host_float(fields, LUDO_FIELD_DELAY),
    };
    desc.has_filter = filter_of(fields, &desc.filter);
    desc.has_hold = present(fields, LUDO_FIELD_HOLD, &desc.hold);
    const char *problem = ludo_voice_problem(&desc, in->constants->sample_rate);
    if (problem != NULL) {
        return refuse(in, problem);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_HANDLE,
                        .type = type,
                        .as.handle = in->host->play(in->host->context, &desc)};
    return FLOW_NORMAL;
}

static flow set_voice(ludo_interp *in, ludo_voice_id voice, const ludo_value *fields) {
    ludo_voice_patch patch = {0};
    patch.has_frequency = present(fields, LUDO_FIELD_FREQUENCY, &patch.frequency);
    patch.has_amplitude = present(fields, LUDO_FIELD_AMPLITUDE, &patch.amplitude);
    patch.has_pan = present(fields, LUDO_FIELD_PAN, &patch.pan);
    patch.has_filter = filter_of(fields, &patch.filter);
    patch.has_cutoff = present(fields, LUDO_FIELD_CUTOFF, &patch.cutoff);
    patch.has_resonance = present(fields, LUDO_FIELD_RESONANCE, &patch.resonance);
    const char *problem = ludo_patch_problem(&patch, in->constants->sample_rate);
    if (problem != NULL) {
        return refuse(in, problem);
    }
    in->host->set_voice(in->host->context, voice, &patch);
    return FLOW_NORMAL;
}

/* A `player: int = 0` argument (ch6 6.4.4), or its default. */
static int player_of(const ludo_value *args, size_t count, size_t index) {
    return index < count ? (int)(int64_t)args[index].as.bits : 0;
}

/* ch6 6.4.7.2. The argument is a `?i32`, or an i32 that goes where one is wanted. */
static flow set_keyboard_player(ludo_interp *in, const ludo_value *arg) {
    const bool optional = arg->kind == LUDO_VALUE_AGGREGATE;
    int player = LUDO_NO_PLAYER;
    if (!optional || arg->tag == 1) {
        player = (int)(int64_t)(optional ? arg->items[0].as.bits : arg->as.bits);
        const char *problem = ludo_keyboard_player_problem(player);
        if (problem != NULL) {
            return refuse(in, problem);
        }
    }
    in->host->set_keyboard_player(in->host->context, player);
    return FLOW_NORMAL;
}

/* A call that reaches the host or the latch, its arguments evaluated and of
   the types the checker's row gives. A new call is a new case. */
static flow eval_facade(ludo_interp *in, ludo_facade_call which, const ludo_value *args,
                        size_t count, ludo_type_id type, ludo_value *out) {
    const ludo_host *host = in->host;
    ludo_text_desc text = {0};
    size_t length = 0;
    flow result = FLOW_NORMAL;
    *out = unit();
    switch (which) {
    case LUDO_FACADE_PRINT: { /* ch6 12.6: one line of the program's output */
        const uint8_t *bytes = bytes_of(in, &args[0], &length);
        if (bytes == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        host->print(host->context, bytes, length);
        return FLOW_NORMAL;
    }
    case LUDO_FACADE_SET_CANVAS:
        /* The window opened with it (ludo_program_style); there is no call to
           make (ch5 9.4). */
        return FLOW_NORMAL;
    case LUDO_FACADE_RGB8:
        *out = make_color(type, args[0].as.bits, args[1].as.bits, args[2].as.bits, 255);
        return FLOW_NORMAL;
    case LUDO_FACADE_RGBA8:
        *out = make_color(type, args[0].as.bits, args[1].as.bits, args[2].as.bits, args[3].as.bits);
        return FLOW_NORMAL;
    case LUDO_FACADE_SET_CAMERA:
        return set_camera(in, args[0].as.handle, args[1].items);
    case LUDO_FACADE_TO_WORLD:
    case LUDO_FACADE_TO_LOGICAL: {
        const ludo_target_view *view = ludo_target_of(&in->targets, args[0].as.handle);
        const ludo_vec2 point = host_vec2(&args[1]);
        const ludo_vec2 value = which == LUDO_FACADE_TO_WORLD
                                    ? ludo_camera_to_world(&view->camera, view->size, point)
                                    : ludo_camera_to_logical(&view->camera, view->size, point);
        return make_vec2(in, value.x, value.y, out) ? FLOW_NORMAL
                                                    : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    case LUDO_FACADE_FILL_RECT:
        fill_rect(in, args[0].as.handle, args[1].items);
        return FLOW_NORMAL;
    case LUDO_FACADE_FILL_ELLIPSE:
        fill_ellipse(in, args[0].as.handle, args[1].items);
        return FLOW_NORMAL;
    case LUDO_FACADE_STROKE_RECT:
        stroke_rect(in, args[0].as.handle, args[1].items);
        return FLOW_NORMAL;
    case LUDO_FACADE_STROKE_LINE:
        stroke_line(in, args[0].as.handle, args[1].items);
        return FLOW_NORMAL;
    case LUDO_FACADE_STROKE_ELLIPSE:
        stroke_ellipse(in, args[0].as.handle, args[1].items);
        return FLOW_NORMAL;
    case LUDO_FACADE_FILL_TRIANGLE:
        fill_triangle(in, args[0].as.handle, args[1].items);
        return FLOW_NORMAL;
    case LUDO_FACADE_STROKE_TRIANGLE:
        stroke_triangle(in, args[0].as.handle, args[1].items);
        return FLOW_NORMAL;
    case LUDO_FACADE_STROKE_SPRITE:
        return stroke_sprite(in, args[0].as.handle, args[1].items);
    case LUDO_FACADE_FILL_SPRITE:
        return fill_sprite(in, args[0].as.handle, args[1].items);
    case LUDO_FACADE_FILL_TEXT:
        result = host_text(in, args[1].items, &text);
        if (result == FLOW_NORMAL) {
            host->fill_text(host->context, args[0].as.handle, &text);
        }
        return result;
    case LUDO_FACADE_MEASURE_TEXT:
        result = host_text(in, args[0].items, &text);
        if (result == FLOW_NORMAL) {
            ludo_text_metrics metrics = host->measure_text(host->context, &text);
            result = measured(in, type, &metrics, out);
        }
        return result;
    case LUDO_FACADE_IMAGE_SIZE: {
        const ludo_vec2 size = host->image_size(host->context, args[0].as.handle);
        return make_vec2(in, size.x, size.y, out) ? FLOW_NORMAL
                                                  : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    case LUDO_FACADE_READ_PIXELS:
        return read_pixels(in, args[0].as.handle, type, out);
    case LUDO_FACADE_IMAGE_VERSION:
        *out = integer(type, host->image_version(host->context, args[0].as.handle));
        return FLOW_NORMAL;
    case LUDO_FACADE_SLICE_IMAGE:
        return slice_image(in, args, type, out);
    case LUDO_FACADE_CREATE_TARGET_IMAGE:
        return make_image(in, LUDO_MADE_TARGET_IMAGE, host_vec2(&args[0]), type, out);
    case LUDO_FACADE_CREATE_PIXEL_IMAGE:
        return make_image(in, LUDO_MADE_PIXEL_IMAGE, host_vec2(&args[0]), type, out);
    case LUDO_FACADE_GET_PIXELS:
        return get_pixels(in, args[0].as.handle, type, out);
    case LUDO_FACADE_RESIZE_IMAGE:
        return resize_image(in, args[0].as.handle, host_vec2(&args[1]), out);
    case LUDO_FACADE_DECODE_IMAGE:
        return decode_image(in, args[0].as.handle, &args[1], type, out);
    case LUDO_FACADE_DRAW_INTO:
        if (in->input == NULL) {
            break;
        }
        return draw_into(in, args[0].as.handle, type, out);
    case LUDO_FACADE_PLAY:
        return play(in, args[0].items, type, out);
    case LUDO_FACADE_STOP:
        host->stop(host->context, args[0].as.handle);
        return FLOW_NORMAL;
    case LUDO_FACADE_STOP_ALL:
        host->stop_all(host->context);
        return FLOW_NORMAL;
    case LUDO_FACADE_GET_VOICE:
        return optional(
            in, type, host->voice_is_live(host->context, args[0].as.handle) ? &args[0] : NULL, out);
    case LUDO_FACADE_SET_VOICE:
        return set_voice(in, args[0].as.handle, args[1].items);
    case LUDO_FACADE_CURSOR:
        *out = integer(type, host->audio_cursor(host->context));
        return FLOW_NORMAL;
    case LUDO_FACADE_SAMPLE_RATE:
        *out = integer(type, (uint64_t)(int64_t)in->constants->sample_rate);
        return FLOW_NORMAL;
    case LUDO_FACADE_TO_SECONDS: /* ch6 5.2.7 */
        *out = number(type, (double)args[0].as.bits / (double)(int64_t)args[1].as.bits);
        return FLOW_NORMAL;
    case LUDO_FACADE_DIRECTION: {
        if (in->input == NULL) {
            break;
        }
        int player = player_of(args, count, 1);
        ludo_vec2 value = count > 0 && args[0].tag == 1
                              ? ludo_input_direction_right(in->input, player)
                              : ludo_input_direction_left(in->input, player);
        return make_vec2(in, value.x, value.y, out) ? FLOW_NORMAL
                                                    : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    case LUDO_FACADE_BUTTON_DOWN:
    case LUDO_FACADE_BUTTON_PRESSED:
    case LUDO_FACADE_BUTTON_RELEASED: {
        if (in->input == NULL) {
            break;
        }
        ludo_button button = (ludo_button)args[0].tag;
        int player = player_of(args, count, 1);
        *out = boolean(which == LUDO_FACADE_BUTTON_DOWN
                           ? ludo_input_button_down(in->input, button, player)
                       : which == LUDO_FACADE_BUTTON_PRESSED
                           ? ludo_input_button_pressed(in->input, button, player)
                           : ludo_input_button_released(in->input, button, player));
        return FLOW_NORMAL;
    }
    case LUDO_FACADE_CONNECTED:
    case LUDO_FACADE_GAMEPAD_PRESENT: {
        if (in->input == NULL) {
            break;
        }
        const int player = player_of(args, count, 0);
        *out =
            boolean(which == LUDO_FACADE_CONNECTED ? ludo_input_connected(in->input, player)
                                                   : ludo_input_gamepad_present(in->input, player));
        return FLOW_NORMAL;
    }
    case LUDO_FACADE_KEY_DOWN:
    case LUDO_FACADE_KEY_PRESSED:
    case LUDO_FACADE_KEY_RELEASED: {
        if (in->input == NULL) {
            break;
        }
        ludo_key key = (ludo_key)args[0].tag;
        *out =
            boolean(which == LUDO_FACADE_KEY_DOWN      ? ludo_input_key_down(in->input, key)
                    : which == LUDO_FACADE_KEY_PRESSED ? ludo_input_key_pressed(in->input, key)
                                                       : ludo_input_key_released(in->input, key));
        return FLOW_NORMAL;
    }
    case LUDO_FACADE_POINTER_POSITION:
    case LUDO_FACADE_POINTER_MOTION:
    case LUDO_FACADE_SCROLL: {
        if (in->input == NULL) {
            break;
        }
        const ludo_vec2 value = which == LUDO_FACADE_SCROLL           ? in->input->pointer.scroll
                                : which == LUDO_FACADE_POINTER_MOTION ? in->input->pointer.motion
                                                                      : in->input->pointer.position;
        return make_vec2(in, value.x, value.y, out) ? FLOW_NORMAL
                                                    : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    case LUDO_FACADE_POINTER_OVER:
    case LUDO_FACADE_POINTER_LOCKED:
    case LUDO_FACADE_CURSOR_VISIBLE:
        if (in->input == NULL) {
            break;
        }
        *out = boolean(which == LUDO_FACADE_POINTER_OVER     ? in->input->pointer.over
                       : which == LUDO_FACADE_POINTER_LOCKED ? in->input->pointer.locked
                                                             : !in->input->pointer.cursor_hidden);
        return FLOW_NORMAL;
    case LUDO_FACADE_SET_CURSOR_VISIBLE:
        host->set_cursor_visible(host->context, args[0].as.boolean);
        return FLOW_NORMAL;
    case LUDO_FACADE_REQUEST_POINTER_LOCK:
        host->request_pointer_lock(host->context);
        return FLOW_NORMAL;
    case LUDO_FACADE_RELEASE_POINTER_LOCK:
        host->release_pointer_lock(host->context);
        return FLOW_NORMAL;
    case LUDO_FACADE_SET_KEYBOARD_PLAYER:
        return set_keyboard_player(in, &args[0]);
    case LUDO_FACADE_POINTER_DOWN:
    case LUDO_FACADE_POINTER_PRESSED:
    case LUDO_FACADE_POINTER_RELEASED: {
        if (in->input == NULL) {
            break;
        }
        const ludo_pointer_button button = (ludo_pointer_button)args[0].tag;
        *out =
            boolean(which == LUDO_FACADE_POINTER_DOWN ? ludo_input_pointer_down(in->input, button)
                    : which == LUDO_FACADE_POINTER_PRESSED
                        ? ludo_input_pointer_pressed(in->input, button)
                        : ludo_input_pointer_released(in->input, button));
        return FLOW_NORMAL;
    }
    case LUDO_FACADE_TEXT: {
        if (in->input == NULL) {
            break;
        }
        const uint8_t *bytes = ludo_input_text(in->input, &length);
        return view_bytes(in, type, bytes, length, out);
    }
    case LUDO_FACADE_ANY_PRESSED:
        if (in->input == NULL) {
            break;
        }
        *out = boolean(ludo_input_any_pressed(in->input));
        return FLOW_NORMAL;
    case LUDO_FACADE_LAST_SOURCE:
        if (in->input == NULL) {
            break;
        }
        *out = (ludo_value){
            .kind = LUDO_VALUE_AGGREGATE, .type = type, .tag = (uint32_t)in->input->source};
        return FLOW_NORMAL;
    case LUDO_FACADE_RENDER_SCALE:
        if (in->input == NULL) {
            break;
        }
        *out = number(type, (double)in->input->render_scale);
        return FLOW_NORMAL;
    case LUDO_FACADE_SET_RENDER_SCALE:
        host->set_render_scale(host->context, (float)args[0].as.number);
        return FLOW_NORMAL;
    case LUDO_FACADE_STORAGE_WRITE: { /* ch6 8.10 */
        const uint8_t *bytes = bytes_of(in, &args[1], &length);
        if (bytes == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        ludo_host_status status =
            host->storage_write(host->context, args[0].as.handle, bytes, length);
        return outcome(in, type, status != LUDO_HOST_OK, unit(), out);
    }
    case LUDO_FACADE_STORAGE_READ: { /* ch6 8.6; copied, so no later write shows (8.6.1) */
        const uint8_t *bytes = NULL;
        if (!host->storage_read(host->context, args[0].as.handle, &bytes, &length)) {
            return optional(in, type, NULL, out);
        }
        ludo_value view;
        result = view_bytes(in, type_at(in, type)->inner, bytes, length, &view);
        return result == FLOW_NORMAL ? optional(in, type, &view, out) : result;
    }
    case LUDO_FACADE_LIST_FILES: { /* ch6 8.22 */
        const ludo_file_status status = host->list_files(host->context, args[0].as.handle, &length);
        return file_outcome(in, type, status, integer(LUDO_TYPE_ID_OF(LUDO_TYPE_USIZE), length),
                            out);
    }
    case LUDO_FACADE_LISTED_FILE: { /* copied, so no later listing shows (ch6 8.24) */
        const uint8_t *path = NULL;
        const size_t listed = host->listed_file(host->context, args[0].as.handle,
                                                (size_t)args[1].as.bits, &path, &length);
        return path != NULL ? view_bytes(in, type, path, length, out)
                            : out_of_bounds(in, args[1].as.bits, listed);
    }
    case LUDO_FACADE_READ_FILE: {
        const uint8_t *path = bytes_of(in, &args[1], &length);
        if (path == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        const uint8_t *bytes = NULL;
        ludo_file_status status =
            host->read_file(host->context, args[0].as.handle, path, length, &bytes, &length);
        ludo_value view = unit();
        if (status == LUDO_FILE_OK &&
            !copy_bytes(in, type_at(in, type)->inner, bytes, length, &view)) {
            status = LUDO_FILE_NO_MEMORY;
        }
        return file_outcome(in, type, status, view, out);
    }
    case LUDO_FACADE_WRITE_FILE: { /* ch6 8.26 */
        size_t path_length = 0;
        const uint8_t *path = bytes_of(in, &args[1], &path_length);
        const uint8_t *bytes = bytes_of(in, &args[2], &length);
        if (path == NULL || bytes == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        const ludo_file_status status =
            host->write_file(host->context, args[0].as.handle, path, path_length, bytes, length);
        return file_outcome(in, type, status, unit(), out);
    }
    case LUDO_FACADE_FILE_VERSION: { /* ch6 8.27 */
        const uint8_t *path = bytes_of(in, &args[1], &length);
        if (path == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        uint64_t version = 0;
        const ludo_file_status status =
            host->file_version(host->context, args[0].as.handle, path, length, &version);
        return file_outcome(in, type, status, integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U64), version),
                            out);
    }
    case LUDO_FACADE_DELETE_FILE: { /* ch6 8.28 */
        const uint8_t *path = bytes_of(in, &args[1], &length);
        if (path == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        const ludo_file_status status =
            host->delete_file(host->context, args[0].as.handle, path, length);
        return file_outcome(in, type, status, unit(), out);
    }
    case LUDO_FACADE_RENAME_FILE: { /* ch6 8.29 */
        size_t to_length = 0;
        const uint8_t *path = bytes_of(in, &args[1], &length);
        const uint8_t *to = bytes_of(in, &args[2], &to_length);
        if (path == NULL || to == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        const ludo_file_status status =
            host->rename_file(host->context, args[0].as.handle, path, length, to, to_length);
        return file_outcome(in, type, status, unit(), out);
    }
    }
    /* What only a frame has, asked for before the first one: the latch, or an image's target. The
       checker refuses it (ch6 6.8.2.1, 4.12.3) but for what it leaves to the engines
       (check_early.c). */
    return stop(in, LUDO_INTERP_UNCHECKED);
}

/* The chain is read off as the calls end, so one that does not fault pays nothing
   for it. Kept past the turn. With no memory the chain is cut at its outer end. */
static void note_call(ludo_interp *in, ludo_node_id id, ludo_node_id callee) {
    fault_state *of = &in->fault;
    fault_call *grown =
        ludo_arena_grow(&in->arena, of->calls, of->call_count, &of->call_capacity, sizeof *grown);
    if (grown != NULL) {
        of->calls = grown;
        of->calls[of->call_count++] = (fault_call){id, callee};
    }
}

static flow eval_call(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id callee = first(in, id);
    ludo_node_id args_node = next(in, callee);
    const ludo_node_fact *fact = &in->facts[callee];
    ludo_value *args = NULL;
    size_t count = 0;
    arguments written = {.receiver = in->facts[id].ref == LUDO_REF_UFCS ? first(in, callee) : 0,
                         .rest = args_node};
    in->executed[callee] = true;
    if (fact->ref == LUDO_REF_LIST_METHOD) {
        return eval_list_method(in, f, id, out);
    }
    if (fact->ref == LUDO_REF_LIST_FROM) {
        in->executed[first(in, callee)] = true;
        return eval_list_from(in, f, id, out);
    }
    if (fact->ref == LUDO_REF_FORMAT) {
        return eval_format(in, f, id, out);
    }
    if (fact->ref == LUDO_REF_CHARS) {
        return eval_chars(in, f, id, out);
    }
    if (fact->ref == LUDO_REF_TEXT_METHOD) {
        return eval_text_method(in, f, id, out);
    }
    if (fact->ref == LUDO_REF_FACADE) {
        if (written.receiver == 0) {
            mark_path(in, callee);
        }
        flow result = eval_args(in, f, written, 0, false, &args, &count);
        if (result == FLOW_NORMAL) {
            in->host_call = id;
            result = eval_facade(in, (ludo_facade_call)fact->index, args, count, in->facts[id].type,
                                 out);
            in->host_call = 0;
        }
        return result;
    }
    if (fact->ref == LUDO_REF_VEC2_NEW || fact->ref == LUDO_REF_IVEC2_NEW ||
        fact->ref == LUDO_REF_ASSERT || fact->ref == LUDO_REF_PANIC) {
        in->executed[first(in, callee)] = true;
        flow result = eval_args(in, f, written, 0, false, &args, &count);
        if (result != FLOW_NORMAL) {
            return result;
        }
        if (fact->ref == LUDO_REF_ASSERT || fact->ref == LUDO_REF_PANIC) {
            return declare_bug(in, args_node, args, count, out);
        }
        if (fact->ref == LUDO_REF_IVEC2_NEW) {
            *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                                .type = LUDO_TYPE_ID_OF(LUDO_TYPE_IVEC2),
                                .count = count,
                                .items = args};
            return FLOW_NORMAL;
        }
        return make_vec2(in, (float)args[0].as.number, (float)args[1].as.number, out)
                   ? FLOW_NORMAL
                   : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    if (fact->ref == LUDO_REF_VARIANT) {
        flow result = eval_args(in, f, written, fact->target, false, &args, &count);
        if (result != FLOW_NORMAL) {
            return result;
        }
        if (kind_of(in, callee) == LUDO_AST_MEMBER) {
            in->executed[first(in, callee)] = true;
            mark_module(in, first(in, callee));
            /* ch2 4.6.1: Type.variant(payload). */
            *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                                .type = in->facts[id].type,
                                .tag = fact->index,
                                .count = count,
                                .items = args};
            return FLOW_NORMAL;
        }
        return optional(in, in->facts[id].type, &args[0], out); /* some(x) */
    }
    ludo_node_id decl = 0;
    const ludo_type_id *type_args = NULL;
    if (fact->ref == LUDO_REF_MEMBER) {
        decl = dispatch(in, f, fact);
        if (decl == 0) {
            return stop(in, LUDO_INTERP_UNCHECKED); /* called without its type arguments */
        }
    } else if (fact->ref == LUDO_REF_DECL && kind_of(in, fact->target) == LUDO_AST_FN) {
        decl = fact->target;
        if (written.receiver == 0) {
            mark_module(in, callee);
        }
        if (in->facts[id].instance != 0) {
            type_args = instance_args(in, f, id);
            if (type_args == NULL) {
                return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
            }
        }
    } else if (fact->ref == LUDO_REF_LOCAL) {
        /* ch2 7.1: a function value is a pointer to a named declaration. */
        ludo_value pointer;
        flow result = eval_place(in, f, callee, &pointer);
        if (result != FLOW_NORMAL) {
            return result;
        }
        decl = pointer.as.fn;
    } else {
        return stop(in, LUDO_INTERP_UNCHECKED);
    }
    flow result = eval_args(in, f, written, child_of_kind(in, decl, LUDO_AST_PARAMS),
                            carries_view(in, in->facts[id].type), &args, &count);
    if (result != FLOW_NORMAL) {
        return result;
    }
    if (ludo_stack_is_used_up(in->stack_end, in->nesting)) {
        in->fault.callee = decl;
        return fault(in, LUDO_FAULT_CALL_DEPTH);
    }
    result = call(in, decl, type_args, args, count, out);
    if (result == FLOW_STOP && in->status == LUDO_INTERP_FAULT) {
        note_call(in, id, decl);
    }
    return result;
}

/* ch6 4.8.6, 4.9.10, ch5 9.2: what was negotiated before the program ran. */
static flow eval_facade_value(ludo_interp *in, ludo_node_id id, ludo_value *out) {
    ludo_facade_value which = (ludo_facade_value)in->facts[id].index;
    if (which == LUDO_VALUE_CANVAS_SIZE) {
        ludo_vec2 size = in->constants->canvas_size;
        return make_vec2(in, size.x, size.y, out) ? FLOW_NORMAL
                                                  : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    *out = (ludo_value){.kind = LUDO_VALUE_HANDLE,
                        .type = in->facts[id].type,
                        .as.handle = which == LUDO_VALUE_DEFAULT_FONT ? in->constants->default_font
                                                                      : in->constants->debug_image};
    return FLOW_NORMAL;
}

static flow eval_member(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    const ludo_node_fact *fact = &in->facts[id];
    ludo_node_id receiver = first(in, id);
    if (fact->ref == LUDO_REF_DECL) {
        mark_module(in, id);
        return kind_of(in, fact->target) == LUDO_AST_FN ? eval_name(in, id, out)
                                                        : eval_place(in, f, id, out);
    }
    if (fact->ref == LUDO_REF_VARIANT) {
        in->executed[receiver] = true;
        mark_module(in, receiver);
        *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE, .type = fact->type, .tag = fact->index};
        return FLOW_NORMAL;
    }
    if (fact->ref == LUDO_REF_FACADE_VARIANT) {
        mark_path(in, receiver);
        *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE, .type = fact->type, .tag = fact->index};
        return FLOW_NORMAL;
    }
    if (fact->ref == LUDO_REF_FACADE_VALUE) {
        mark_path(in, receiver);
        return eval_facade_value(in, id, out);
    }
    ludo_value *value = NULL;
    flow result = locate(in, f, receiver, &value);
    if (result != FLOW_NORMAL) {
        return result;
    }
    bool chained = tkind(in, in->facts[receiver].type) == LUDO_TYPE_OPTIONAL;
    if (chained) {
        /* ch2 9.8: ?. short-circuits, and the whole chain is optional. */
        if (value->tag == 0) {
            return optional(in, fact->type, NULL, out);
        }
        value = &value->items[0];
    }
    ludo_value link;
    if (fact->ref == LUDO_REF_LEN) {
        /* A TextBuf's len is what it holds, not its two fields (ch2 17.6). */
        size_t count = value->count;
        if (value->kind == LUDO_VALUE_STRING && literal_bytes(in, value->as.node, &count) == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        link = tkind(in, value->type) == LUDO_TYPE_TEXTBUF
                   ? value->items[1]
                   : integer(LUDO_TYPE_ID_OF(LUDO_TYPE_USIZE), (uint64_t)count);
    } else if (fact->ref == LUDO_REF_CHANNEL) {
        link = integer(LUDO_TYPE_ID_OF(LUDO_TYPE_U8),
                       (value->as.bits >> (8u * fact->index)) & 0xFFu); /* make_color */
    } else if (value->kind != LUDO_VALUE_AGGREGATE || fact->index >= value->count) {
        return stop(in, LUDO_INTERP_UNCHECKED);
    } else if (!copy(in, &value->items[fact->index], &link)) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    if (chained) {
        return optional(in, fact->type, &link, out);
    }
    *out = link;
    return FLOW_NORMAL;
}

static flow eval_binary(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id left = first(in, id);
    ludo_node_id right = next(in, left);
    ludo_token_kind op = token_kind(in, id);
    ludo_value a;
    ludo_value b;
    flow result = eval(in, f, left, &a);
    if (result != FLOW_NORMAL) {
        return result;
    }
    if (op == LUDO_TOK_KW_AND || op == LUDO_TOK_KW_OR) {
        if (a.kind == LUDO_VALUE_AGGREGATE) {
            /* ch2 9.8: unwrap-or, selected by the left operand's static type. */
            if (a.tag == 1) {
                bool whole = in->facts[id].type == in->facts[left].type; /* the right is a ?T too */
                *out = whole ? a : a.items[0];
                return FLOW_NORMAL;
            }
            return eval_as(in, f, right, in->facts[id].type, out); /* ch2 9.11 */
        }
        if (a.as.boolean == (op == LUDO_TOK_KW_OR)) {
            *out = a;
            return FLOW_NORMAL;
        }
        return eval(in, f, right, out);
    }
    result = eval(in, f, right, &b);
    if (result != FLOW_NORMAL) {
        return result;
    }
    if (op == LUDO_TOK_EQ_EQ || op == LUDO_TOK_BANG_EQ || op == LUDO_TOK_LT ||
        op == LUDO_TOK_LT_EQ || op == LUDO_TOK_GT || op == LUDO_TOK_GT_EQ) {
        ludo_type_kind kind = tkind(in, base_of(in, in->facts[left].type));
        if (a.kind == LUDO_VALUE_STRING) {
            return stop(in,
                        LUDO_INTERP_UNCHECKED); /* comparing text: the checker leaves it pending */
        }
        if (kind == LUDO_TYPE_ENUM || kind == LUDO_TYPE_FACADE) {
            /* ch2 16.2.1: no payload and no order, so the variant is the whole value. */
            *out = boolean((a.tag == b.tag) == (op == LUDO_TOK_EQ_EQ));
            return FLOW_NORMAL;
        }
        *out = boolean(
            compare(&a, &b, op, kind == LUDO_TYPE_F32 || kind == LUDO_TYPE_F64, is_signed(kind)));
        return FLOW_NORMAL;
    }
    if (op == LUDO_TOK_RANGE || op == LUDO_TOK_REV_RANGE) {
        ludo_value *bounds = items(in, 2);
        if (bounds == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        bounds[0] = a;
        bounds[1] = b;
        *out = (ludo_value){
            .kind = LUDO_VALUE_AGGREGATE, .type = in->facts[id].type, .count = 2, .items = bounds};
        return FLOW_NORMAL;
    }
    return arithmetic(in, op, in->facts[id].type, &a, &b, out);
}

static flow eval_unary(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_value value;
    flow result = eval(in, f, first(in, id), &value);
    if (result != FLOW_NORMAL) {
        return result;
    }
    ludo_token_kind op = token_kind(in, id);
    ludo_type_id type = in->facts[id].type;
    if (op == LUDO_TOK_KW_NOT) {
        *out = boolean(!value.as.boolean);
        return FLOW_NORMAL;
    }
    if (op == LUDO_TOK_TILDE) {
        ludo_type_kind kind = tkind(in, base_of(in, type));
        uint64_t bits = ~value.as.bits;
        if (!is_signed(kind) && width(kind) < 64) {
            bits &= ((uint64_t)1 << width(kind)) - 1;
        }
        *out = integer(type, bits);
        return FLOW_NORMAL;
    }
    ludo_value zero = value;
    if (value.kind == LUDO_VALUE_FLOAT) {
        *out = number(type, -value.as.number);
        return FLOW_NORMAL;
    }
    if (value.kind == LUDO_VALUE_AGGREGATE) {
        return make_vec2(in, -(float)value.items[0].as.number, -(float)value.items[1].as.number,
                         out)
                   ? FLOW_NORMAL
                   : stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    if (kind_of(in, first(in, id)) == LUDO_AST_LITERAL) {
        *out = integer(type, 0 - value.as.bits); /* ch1 3.2.1: in range, the least included */
        return FLOW_NORMAL;
    }
    zero.as.bits = 0;
    result = arithmetic(in, LUDO_TOK_MINUS, type, &zero, &value, out);
    if (result == FLOW_STOP && in->status == LUDO_INTERP_FAULT) {
        in->fault.values[0] = in->fault.values[1]; /* the zero is not the program's */
        in->fault.values[0].name = "operand";
        in->fault.value_count = 1;
    }
    return result;
}

/* ch2 10.8: success yields T; a failure takes the tail, which yields a T or
   leaves (ch1 7.14.1: `rescue return` propagates the same error value). */
static flow eval_rescue(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    ludo_node_id operand = first(in, id);
    ludo_node_id tail = next(in, operand);
    ludo_value value;
    flow result = eval(in, f, operand, &value);
    if (result != FLOW_NORMAL) {
        return result;
    }
    if (value.tag == 0) {
        *out = value.items[0];
        return FLOW_NORMAL;
    }
    in->executed[tail] = true;
    ludo_ast_kind kind = kind_of(in, tail);
    if (kind == LUDO_AST_RETURN && tkind(in, in->result_type) == LUDO_TYPE_UNIT) {
        in->returned = unit(); /* ch2 10.8.1: nothing carries the error */
        return FLOW_RETURN;
    }
    if (kind == LUDO_AST_RETURN) {
        ludo_value *payload = items(in, 1);
        if (payload == NULL) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        payload[0] = value.items[0];
        in->returned = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                                    .type = in->result_type,
                                    .tag = 1,
                                    .count = 1,
                                    .items = payload};
        return FLOW_RETURN;
    }
    if (kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE) {
        return kind == LUDO_AST_BREAK ? FLOW_BREAK : FLOW_CONTINUE;
    }
    if (kind == LUDO_AST_HANDLER) {
        if (!bind(in, f, tail, value.items[0])) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        result = exec_block(in, f, first(in, tail));
        /* ch2 10.8: the handler diverges, by checking. */
        return result == FLOW_NORMAL ? stop(in, LUDO_INTERP_UNCHECKED) : result;
    }
    return eval_as(in, f, tail, in->facts[id].type, out); /* a default value of type T */
}

static flow eval_kind(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    switch (kind_of(in, id)) {
    case LUDO_AST_LITERAL:
        return eval_literal(in, id, out);
    case LUDO_AST_IDENT:
        return in->facts[id].ref == LUDO_REF_LOCAL ||
                       (in->facts[id].ref == LUDO_REF_DECL &&
                        kind_of(in, in->facts[id].target) != LUDO_AST_FN)
                   ? eval_place(in, f, id, out)
                   : eval_name(in, id, out);
    case LUDO_AST_GROUP:
    case LUDO_AST_MARK:
        return eval(in, f, first(in, id), out);
    case LUDO_AST_BINARY:
        return eval_binary(in, f, id, out);
    case LUDO_AST_UNARY:
        return eval_unary(in, f, id, out);
    case LUDO_AST_MEMBER:
    case LUDO_AST_OPTIONAL_MEMBER:
        return eval_member(in, f, id, out);
    case LUDO_AST_CALL:
        return eval_call(in, f, id, out);
    case LUDO_AST_RESCUE:
        return eval_rescue(in, f, id, out);
    case LUDO_AST_CAST:
        return eval_cast(in, f, id, out);
    case LUDO_AST_BRACKET:
        return is_range(in, in->facts[first(in, next(in, first(in, id)))].type)
                   ? eval_slice(in, f, id, out)
                   : eval_place(in, f, id, out);
    case LUDO_AST_AGGREGATE:
        return eval_aggregate(in, f, id, out);
    case LUDO_AST_ERROR:
    case LUDO_AST_DEREF:
    case LUDO_AST_ROOT:
    case LUDO_AST_DISCARD:
    case LUDO_AST_NAMED_ITEM:
    case LUDO_AST_KEYED_ITEM:
    case LUDO_AST_HANDLER:
    case LUDO_AST_MODULE:
    case LUDO_AST_EXPLICIT:
    case LUDO_AST_LIBRARY:
    case LUDO_AST_USE:
    case LUDO_AST_ATTRIBUTE:
    case LUDO_AST_TYPE_DECL:
    case LUDO_AST_CONST:
    case LUDO_AST_FN:
    case LUDO_AST_EXTERN_FN:
    case LUDO_AST_EXTERN_ITEM:
    case LUDO_AST_PERSIST:
    case LUDO_AST_FRAME:
    case LUDO_AST_IMPL:
    case LUDO_AST_GENERIC_PARAMS:
    case LUDO_AST_GENERIC_PARAM:
    case LUDO_AST_CONSTRAINTS:
    case LUDO_AST_PARAMS:
    case LUDO_AST_PARAM:
    case LUDO_AST_RETURNS:
    case LUDO_AST_STRUCT:
    case LUDO_AST_FIELD:
    case LUDO_AST_ENUM:
    case LUDO_AST_VARIANT:
    case LUDO_AST_DISTINCT:
    case LUDO_AST_INTERFACE:
    case LUDO_AST_FN_TYPE:
    case LUDO_AST_NAMED_TYPE:
    case LUDO_AST_GENERIC_ARGS:
    case LUDO_AST_OPTIONAL_TYPE:
    case LUDO_AST_POINTER_TYPE:
    case LUDO_AST_VIEW_TYPE:
    case LUDO_AST_ARRAY_TYPE:
    case LUDO_AST_MUTABLE_TYPE:
    case LUDO_AST_FALLIBLE_TYPE:
    case LUDO_AST_BLOCK:
    case LUDO_AST_LET:
    case LUDO_AST_BINDINGS:
    case LUDO_AST_ASSIGN:
    case LUDO_AST_COMPOUND_ASSIGN:
    case LUDO_AST_EXPR_STMT:
    case LUDO_AST_TAIL:
    case LUDO_AST_RETURN:
    case LUDO_AST_BREAK:
    case LUDO_AST_CONTINUE:
    case LUDO_AST_DEFER:
    case LUDO_AST_MODIFIER:
    case LUDO_AST_IF:
    case LUDO_AST_BRANCH:
    case LUDO_AST_WHILE:
    case LUDO_AST_FOR:
    case LUDO_AST_BIND_CONDITION:
    case LUDO_AST_UNSAFE:
    case LUDO_AST_MATCH:
    case LUDO_AST_ARM:
    case LUDO_AST_PATTERN_IDENT:
    case LUDO_AST_PATTERN_VARIANT:
    case LUDO_AST_PATTERN_QUALIFIED:
    case LUDO_AST_PATTERN_STRUCT:
    case LUDO_AST_PATTERN_FIELD:
    case LUDO_AST_PATTERN_LITERAL:
    case LUDO_AST_PATTERN_DISCARD:
        /* Unreachable in a CHECKED declaration: a later band's construct
           makes its declaration PENDING, and PENDING is never run. */
        return stop(in, LUDO_INTERP_UNCHECKED);
    }
    return stop(in, LUDO_INTERP_UNCHECKED);
}

static flow eval(ludo_interp *in, frame *f, ludo_node_id id, ludo_value *out) {
    in->executed[id] = true;
    in->nesting++;
    const flow result = blame(in, id, eval_kind(in, f, id, out));
    in->nesting--;
    return result;
}

/* ---- Statements ----------------------------------------------------------------- */

static flow exec(ludo_interp *in, frame *f, ludo_node_id id);

/* Binds what a pattern binds; false when the value is not this pattern. */
static bool matches(ludo_interp *in, frame *f, ludo_node_id pattern, const ludo_value *value,
                    bool *exhausted) {
    in->executed[pattern] = true;
    const ludo_node_fact *fact = &in->facts[pattern];
    ludo_ast_kind kind = kind_of(in, pattern);
    if (kind == LUDO_AST_PATTERN_DISCARD) {
        return true;
    }
    if (fact->ref == LUDO_REF_BINDS) {
        ludo_value bound;
        if (!copy(in, value, &bound) || !bind(in, f, pattern, bound)) {
            *exhausted = true;
            return false;
        }
        return true;
    }
    if ((fact->ref != LUDO_REF_VARIANT && fact->ref != LUDO_REF_FACADE_VARIANT) ||
        value->tag != fact->index) {
        return false;
    }
    if (kind == LUDO_AST_PATTERN_QUALIFIED) {
        return true; /* ch2 4.6: it has no payload, and its child is its type */
    }
    size_t i = 0;
    for (ludo_node_id it = first(in, pattern); it != 0; it = next(in, it), i++) {
        if (i >= value->count || !matches(in, f, it, &value->items[i], exhausted)) {
            return false;
        }
    }
    return true;
}

static flow exec_match(ludo_interp *in, frame *f, ludo_node_id id) {
    ludo_node_id scrutinee = first(in, id);
    ludo_value value;
    flow result = eval(in, f, scrutinee, &value);
    if (result != FLOW_NORMAL) {
        return result;
    }
    for (ludo_node_id arm = next(in, scrutinee); arm != 0; arm = next(in, arm)) {
        bool exhausted = false;
        in->executed[arm] = true;
        if (matches(in, f, first(in, arm), &value, &exhausted)) {
            return exec_block(in, f, next(in, first(in, arm)));
        }
        if (exhausted) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
    }
    /* ch2 4.3: exhaustive by checking, so no arm is a checker bug. */
    return stop(in, LUDO_INTERP_UNCHECKED);
}

/* ch3 12.3: turn i of a range, or false past its end. An inverted range has no
   turns. The bounds are compared as their own type and the difference is
   unsigned, so no turn can wrap. */
static bool range_turn(const ludo_interp *in, const ludo_value *range, size_t i, ludo_value *out) {
    const ludo_type *t = type_at(in, range->type);
    bool descending = t->kind == LUDO_TYPE_REV_RANGE;
    uint64_t low = range->items[descending ? 1 : 0].as.bits;
    uint64_t high = range->items[descending ? 0 : 1].as.bits;
    bool any = is_signed(tkind(in, t->inner)) ? (int64_t)low < (int64_t)high : low < high;
    if (!any || i >= high - low) {
        return false;
    }
    *out = integer(t->inner, descending ? high - 1 - i : low + i);
    return true;
}

static flow exec_for(ludo_interp *in, frame *f, ludo_node_id id) {
    ludo_node_id bindings = first(in, id);
    ludo_node_id subject = next(in, bindings);
    ludo_node_id block = next(in, subject);
    ludo_node_id name = first(in, bindings);
    ludo_node_id index = 0; /* what `xs.pairs()` binds first (ch3 12.4) */
    ludo_value *found = NULL;
    in->executed[bindings] = true;
    if (in->facts[first(in, subject)].ref == LUDO_REF_PAIRS) {
        in->executed[subject] = true;
        in->executed[first(in, subject)] = true;
        subject = first(in, first(in, subject));
        index = name;
        name = next(in, name);
    }
    flow result = locate(in, f, subject, &found);
    if (result != FLOW_NORMAL) {
        return result;
    }
    /* The subject is evaluated once; each turn binds a copy of the element, or
       the element itself where the subject is marked (ch3 12.2). */
    ludo_value over = *found;
    bool places = in->facts[id].index != 0;
    bool range = is_range(in, in->facts[subject].type);
    for (size_t i = 0; range || i < over.count; i++) {
        ludo_value element;
        if (range && !range_turn(in, &over, i, &element)) {
            break;
        }
        if (places) {
            element = ludo_value_ref(&over.items[i]);
        }
        if ((!range && !places && !copy(in, &over.items[i], &element)) ||
            (index != 0 &&
             !bind(in, f, index, integer(LUDO_TYPE_ID_OF(LUDO_TYPE_USIZE), (uint64_t)i))) ||
            !bind(in, f, name, element)) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
        result = exec_block(in, f, block);
        if (result == FLOW_BREAK) {
            break;
        }
        if (result != FLOW_NORMAL && result != FLOW_CONTINUE) {
            return result;
        }
    }
    return FLOW_NORMAL;
}

/* Whether a condition holds. A binding condition holds when its ?T is present,
   and then the name is bound: the check is the bind (ch2 9.8). */
static flow truth(ludo_interp *in, frame *f, ludo_node_id condition, bool *value) {
    bool binds = kind_of(in, condition) == LUDO_AST_BIND_CONDITION;
    ludo_value result;
    in->executed[condition] = true;
    flow outcome = eval(in, f, binds ? first(in, condition) : condition, &result);
    *value = false;
    if (outcome != FLOW_NORMAL) {
        return outcome;
    }
    *value = binds ? result.tag == 1 : result.as.boolean;
    if (binds && *value && !bind(in, f, condition, result.items[0])) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    return FLOW_NORMAL;
}

static flow exec_assign(ludo_interp *in, frame *f, ludo_node_id id) {
    ludo_node_id target = first(in, id);
    ludo_node_id value_node = next(in, target);
    ludo_value value;
    if (kind_of(in, target) == LUDO_AST_DISCARD) {
        in->executed[target] = true; /* ch1 2.2: `_ =` consumes the value */
        return eval(in, f, value_node, &value);
    }
    bool compound = kind_of(in, id) == LUDO_AST_COMPOUND_ASSIGN;
    flow result = compound ? eval(in, f, value_node, &value)
                           : eval_as(in, f, value_node, in->facts[target].type, &value);
    ludo_value *slot_value = NULL;
    if (result == FLOW_NORMAL) {
        result = locate(in, f, target, &slot_value);
    }
    if (result != FLOW_NORMAL) {
        return result;
    }
    if (kind_of(in, id) == LUDO_AST_COMPOUND_ASSIGN) {
        /* ch1 6.5: pure sugar over a = a op b. */
        static const ludo_token_kind ops[] = {LUDO_TOK_PLUS, LUDO_TOK_MINUS, LUDO_TOK_STAR,
                                              LUDO_TOK_SLASH, LUDO_TOK_PERCENT};
        size_t index = (size_t)token_kind(in, id) - (size_t)LUDO_TOK_PLUS_EQ;
        ludo_value combined;
        result = arithmetic(in, ops[index], in->facts[target].type, slot_value, &value, &combined);
        if (result != FLOW_NORMAL) {
            return result;
        }
        *slot_value = combined;
        return FLOW_NORMAL;
    }
    *slot_value = value;
    return FLOW_NORMAL;
}

static flow exec_let(ludo_interp *in, frame *f, ludo_node_id id) {
    ludo_node_id bindings = first(in, id);
    ludo_node_id init = next(in, bindings);
    ludo_node_id name = first(in, bindings);
    ludo_type_id declared = 0;
    if (next(in, init) != 0) {
        declared = in->facts[init].type;
        init = next(in, init);
    }
    ludo_value value;
    in->executed[bindings] = true;
    flow result =
        declared != 0 ? eval_as(in, f, init, declared, &value) : eval(in, f, init, &value);
    if (result != FLOW_NORMAL) {
        return result;
    }
    /* ch3 14.3: a returned group is taken apart whole, one name per value. */
    bool group = next(in, name) != 0;
    size_t i = 0;
    for (ludo_node_id it = name; it != 0; it = next(in, it), i++) {
        in->executed[it] = true;
        if (kind_of(in, it) != LUDO_AST_DISCARD &&
            !bind(in, f, it, group ? value.items[i] : value)) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
    }
    return FLOW_NORMAL;
}

/* A `return` or a tail: one value, the group several make, or a whole group
   another call returned (ch3 14.2). */
static flow exec_return(ludo_interp *in, frame *f, ludo_node_id id) {
    ludo_node_id value = first(in, id);
    in->returned = unit();
    if (value == 0) {
        return FLOW_RETURN;
    }
    const ludo_type *t = type_at(in, in->result_type);
    flow result = FLOW_NORMAL;
    if (t->kind != LUDO_TYPE_GROUP || next(in, value) == 0) {
        result = eval_as(in, f, value, in->result_type, &in->returned);
        return result == FLOW_NORMAL ? FLOW_RETURN : result;
    }
    ludo_value *made = items(in, t->param_count);
    if (made == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    for (size_t i = 0; value != 0 && result == FLOW_NORMAL; value = next(in, value), i++) {
        result = eval_as(in, f, value, t->params[i], &made[i]);
    }
    in->returned = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                                .type = in->result_type,
                                .count = t->param_count,
                                .items = made};
    return result == FLOW_NORMAL ? FLOW_RETURN : result;
}

static flow exec_kind(ludo_interp *in, frame *f, ludo_node_id id) {
    switch (kind_of(in, id)) {
    case LUDO_AST_LET:
        return exec_let(in, f, id);
    case LUDO_AST_ASSIGN:
    case LUDO_AST_COMPOUND_ASSIGN:
        return exec_assign(in, f, id);
    case LUDO_AST_EXPR_STMT: {
        ludo_value ignored;
        return eval(in, f, first(in, id), &ignored);
    }
    case LUDO_AST_TAIL:
    case LUDO_AST_RETURN:
        return exec_return(in, f, id);
    case LUDO_AST_MODIFIER: {
        ludo_node_id statement = first(in, id);
        bool holds = false;
        flow result = truth(in, f, next(in, statement), &holds);
        if (result != FLOW_NORMAL) {
            return result;
        }
        /* ch1 6.13: `if` runs it when true, `unless` when false. */
        return holds == (token_kind(in, id) == LUDO_TOK_KW_IF) ? exec(in, f, statement)
                                                               : FLOW_NORMAL;
    }
    case LUDO_AST_IF:
        for (ludo_node_id branch = first(in, id); branch != 0; branch = next(in, branch)) {
            ludo_node_id head = first(in, branch);
            in->executed[branch] = true;
            if (kind_of(in, head) == LUDO_AST_BLOCK) {
                return exec_block(in, f, head);
            }
            bool holds = false;
            flow result = truth(in, f, head, &holds);
            if (result != FLOW_NORMAL) {
                return result;
            }
            if (holds) {
                return exec_block(in, f, next(in, head));
            }
        }
        return FLOW_NORMAL;
    case LUDO_AST_WHILE: {
        ludo_node_id condition = first(in, id);
        for (;;) {
            bool holds = false;
            flow result = truth(in, f, condition, &holds);
            if (result != FLOW_NORMAL) {
                return result;
            }
            if (!holds) {
                return FLOW_NORMAL;
            }
            result = exec_block(in, f, next(in, condition));
            if (result == FLOW_BREAK) {
                return FLOW_NORMAL;
            }
            if (result != FLOW_NORMAL && result != FLOW_CONTINUE) {
                return result;
            }
        }
    }
    case LUDO_AST_FOR:
        return exec_for(in, f, id);
    case LUDO_AST_MATCH:
        return exec_match(in, f, id);
    case LUDO_AST_BREAK:
        return FLOW_BREAK;
    case LUDO_AST_CONTINUE:
        return FLOW_CONTINUE;
    case LUDO_AST_ERROR:
    case LUDO_AST_DEFER:
    case LUDO_AST_UNSAFE:
    case LUDO_AST_BLOCK:
    case LUDO_AST_MODULE:
    case LUDO_AST_EXPLICIT:
    case LUDO_AST_LIBRARY:
    case LUDO_AST_USE:
    case LUDO_AST_ATTRIBUTE:
    case LUDO_AST_TYPE_DECL:
    case LUDO_AST_CONST:
    case LUDO_AST_FN:
    case LUDO_AST_EXTERN_FN:
    case LUDO_AST_EXTERN_ITEM:
    case LUDO_AST_PERSIST:
    case LUDO_AST_FRAME:
    case LUDO_AST_IMPL:
    case LUDO_AST_GENERIC_PARAMS:
    case LUDO_AST_GENERIC_PARAM:
    case LUDO_AST_CONSTRAINTS:
    case LUDO_AST_PARAMS:
    case LUDO_AST_PARAM:
    case LUDO_AST_RETURNS:
    case LUDO_AST_STRUCT:
    case LUDO_AST_FIELD:
    case LUDO_AST_ENUM:
    case LUDO_AST_VARIANT:
    case LUDO_AST_DISTINCT:
    case LUDO_AST_INTERFACE:
    case LUDO_AST_FN_TYPE:
    case LUDO_AST_NAMED_TYPE:
    case LUDO_AST_GENERIC_ARGS:
    case LUDO_AST_OPTIONAL_TYPE:
    case LUDO_AST_POINTER_TYPE:
    case LUDO_AST_VIEW_TYPE:
    case LUDO_AST_ARRAY_TYPE:
    case LUDO_AST_MUTABLE_TYPE:
    case LUDO_AST_FALLIBLE_TYPE:
    case LUDO_AST_BINDINGS:
    case LUDO_AST_BRANCH:
    case LUDO_AST_BIND_CONDITION:
    case LUDO_AST_ARM:
    case LUDO_AST_PATTERN_IDENT:
    case LUDO_AST_PATTERN_VARIANT:
    case LUDO_AST_PATTERN_QUALIFIED:
    case LUDO_AST_PATTERN_STRUCT:
    case LUDO_AST_PATTERN_FIELD:
    case LUDO_AST_PATTERN_LITERAL:
    case LUDO_AST_PATTERN_DISCARD:
    case LUDO_AST_IDENT:
    case LUDO_AST_ROOT:
    case LUDO_AST_DISCARD:
    case LUDO_AST_LITERAL:
    case LUDO_AST_UNARY:
    case LUDO_AST_BINARY:
    case LUDO_AST_CAST:
    case LUDO_AST_MEMBER:
    case LUDO_AST_OPTIONAL_MEMBER:
    case LUDO_AST_CALL:
    case LUDO_AST_BRACKET:
    case LUDO_AST_MARK:
    case LUDO_AST_DEREF:
    case LUDO_AST_GROUP:
    case LUDO_AST_AGGREGATE:
    case LUDO_AST_NAMED_ITEM:
    case LUDO_AST_KEYED_ITEM:
    case LUDO_AST_RESCUE:
    case LUDO_AST_HANDLER:
        return stop(in, LUDO_INTERP_UNCHECKED); /* see eval_kind */
    }
    return stop(in, LUDO_INTERP_UNCHECKED);
}

static flow exec(ludo_interp *in, frame *f, ludo_node_id id) {
    in->executed[id] = true;
    in->nesting++;
    const flow result = blame(in, id, exec_kind(in, f, id));
    in->nesting--;
    return result;
}

static flow exec_block(ludo_interp *in, frame *f, ludo_node_id block) {
    in->executed[block] = true;
    for (ludo_node_id it = first(in, block); it != 0; it = next(in, it)) {
        flow result = exec(in, f, it);
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    return FLOW_NORMAL;
}

/* A fresh frame per call: every function is top-level and nothing captures
   (ch2 7.2, 7.3), so a body sees its parameters and its own bindings only. */
static flow call(ludo_interp *in, ludo_node_id decl, const ludo_type_id *type_args,
                 const ludo_value *args, size_t count, ludo_value *out) {
    if (in->facts[decl].state != LUDO_CHECK_CHECKED) {
        return stop(in, LUDO_INTERP_UNCHECKED);
    }
    frame f = {.generics = child_of_kind(in, decl, LUDO_AST_GENERIC_PARAMS),
               .type_args = type_args};
    in->executed[decl] = true;
    ludo_node_id params = child_of_kind(in, decl, LUDO_AST_PARAMS);
    size_t i = 0;
    for (ludo_node_id it = first(in, params); it != 0; it = next(in, it), i++) {
        bool by_place = kind_of(in, first(in, it)) == LUDO_AST_MUTABLE_TYPE;
        if (i >= count || (by_place != (args[i].kind == LUDO_VALUE_REF))) {
            return stop(in, LUDO_INTERP_BAD_ARGUMENT);
        }
        if (!bind(in, &f, it, args[i])) {
            return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
        }
    }
    if (i != count) {
        return stop(in, LUDO_INTERP_BAD_ARGUMENT);
    }
    ludo_type_id caller_result = in->result_type;
    in->result_type = type_at(in, in->facts[decl].type)->inner;
    in->returned = unit();
    flow result = exec_block(in, &f, child_of_kind(in, decl, LUDO_AST_BLOCK));
    in->result_type = caller_result;
    if (result == FLOW_STOP) {
        return result;
    }
    *out = in->returned;
    return FLOW_NORMAL;
}

/* ---- Loading -------------------------------------------------------------------- */

/* Not a font or a shader: the reference program declares neither. */
static bool loads(ludo_extern_class class_id) {
    return class_id == LUDO_EXTERN_IMAGE || class_id == LUDO_EXTERN_STORAGE ||
           class_id == LUDO_EXTERN_FOLDER;
}

static flow load_extern(ludo_interp *in, ludo_node_id id) {
    ludo_extern_class class_id = type_at(in, in->facts[id].type)->extern_class;
    uint32_t handle = LUDO_HANDLE_NONE;
    if (!loads(class_id)) {
        return stop(in, LUDO_INTERP_UNCHECKED);
    }
    if (class_id == LUDO_EXTERN_IMAGE) {
        handle = ludo_image_of(in->constants, in->program, id);
    } else if (class_id == LUDO_EXTERN_FOLDER) {
        handle = in->constants->folder;
    } else {
        handle = ludo_storage_of(in->constants, in->program, id);
    }
    if (handle == LUDO_HANDLE_NONE) {
        return blame(in, id, fault(in, LUDO_FAULT_MISSING_ASSET)); /* ch5 8.4 */
    }
    in->executed[id] = true;
    in->executed[first(in, id)] = true;
    if (next(in, first(in, id)) != 0) {
        in->executed[next(in, first(in, id))] = true;
    }
    in->globals[id] =
        (ludo_value){.kind = LUDO_VALUE_HANDLE, .type = in->facts[id].type, .as.handle = handle};
    return FLOW_NORMAL;
}

static flow load_const(ludo_interp *in, ludo_node_id id) {
    frame f = {0};
    ludo_node_id init = first(in, id);
    if (next(in, init) != 0) {
        init = next(in, init);
    }
    in->executed[id] = true;
    return eval_as(in, &f, init, in->facts[id].type, &in->globals[id]);
}

/* ch5 4.4.2: the initialiser runs here, at the declaration's site, once. */
static flow load_persist(ludo_interp *in, ludo_node_id id) {
    in->executed[id] = true;
    store *made = ludo_arena_alloc(&in->arena, sizeof *made);
    if (made == NULL) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    *made = (store){.next = in->stores, .decl = id};
    in->stores = made;
    in->persist = id;
    flow result =
        eval_as(in, &in->top, next(in, first(in, id)), in->facts[id].type, &in->globals[id]);
    in->persist = 0;
    return result;
}

/* Every declaration of one kind, module by module: a module comes after those
   it uses, because a constant may name an earlier one. That is no
   initialisation order (ch4 13.2): nothing here can observe it. */
static flow load_each(ludo_interp *in, ludo_ast_kind kind,
                      flow (*load_one)(ludo_interp *in, ludo_node_id id)) {
    for (size_t m = 0; m < in->program->module_count; m++) {
        const ludo_module *module = &in->program->modules[m];
        for (ludo_node_id it = first(in, module->base + module->file->ast.root); it != 0;
             it = next(in, it)) {
            if (kind_of(in, it) != kind || in->facts[it].state != LUDO_CHECK_CHECKED) {
                continue;
            }
            flow result = load_one(in, it);
            if (result != FLOW_NORMAL) {
                return result;
            }
        }
    }
    return FLOW_NORMAL;
}

static bool is_declaration(ludo_ast_kind kind) {
    return kind == LUDO_AST_ERROR || kind == LUDO_AST_EXPLICIT || kind == LUDO_AST_LIBRARY ||
           kind == LUDO_AST_USE || kind == LUDO_AST_ATTRIBUTE || kind == LUDO_AST_TYPE_DECL ||
           kind == LUDO_AST_CONST || kind == LUDO_AST_FN || kind == LUDO_AST_EXTERN_FN ||
           kind == LUDO_AST_EXTERN_ITEM || kind == LUDO_AST_FRAME || kind == LUDO_AST_IMPL;
}

/* ch5 2.2, 2.4: the entry file's statements and persist initialisers, in
   source order. One that a later band owns stops it, because what follows
   may read what that would have done. */
static flow run_top_level(ludo_interp *in) {
    const ludo_module *entry = &in->program->modules[in->program->module_count - 1];
    in->result_type = LUDO_TYPE_ID_OF(LUDO_TYPE_UNIT);
    for (ludo_node_id it = first(in, entry->base + entry->file->ast.root); it != 0;
         it = next(in, it)) {
        if (is_declaration(kind_of(in, it))) {
            continue;
        }
        if (in->facts[it].state != LUDO_CHECK_CHECKED) {
            return stop(in, LUDO_INTERP_UNCHECKED);
        }
        flow result =
            kind_of(in, it) == LUDO_AST_PERSIST ? load_persist(in, it) : exec(in, &in->top, it);
        if (result != FLOW_NORMAL) {
            return result;
        }
    }
    return FLOW_NORMAL;
}

bool ludo_program_can_start(const ludo_checked_program *program) {
    const ludo_ast_node *nodes = program->ast.nodes;
    for (size_t m = 0; m < program->module_count; m++) {
        const ludo_module *module = &program->modules[m];
        const bool is_entry = m + 1 == program->module_count;
        for (ludo_node_id it = nodes[module->base + module->file->ast.root].first_child; it != 0;
             it = nodes[it].next_sibling) {
            const ludo_node_fact *fact = &program->facts[it];
            const ludo_ast_kind kind = nodes[it].kind;
            if (kind == LUDO_AST_EXTERN_ITEM && !loads(program->types[fact->type].extern_class)) {
                return false;
            }
            if (is_entry && (kind == LUDO_AST_FRAME || !is_declaration(kind)) &&
                fact->state != LUDO_CHECK_CHECKED) {
                return false;
            }
        }
    }
    return true;
}

/* ch5 2.4's order: the constants fold, every declared asset of every module
   resolves, and then top level runs. */
static flow load(ludo_interp *in) {
    flow result = load_each(in, LUDO_AST_CONST, load_const);
    if (result == FLOW_NORMAL) {
        result = load_each(in, LUDO_AST_EXTERN_ITEM, load_extern);
    }
    if (result == FLOW_NORMAL) {
        result = run_top_level(in);
        give_all_back(in);
    }
    return result;
}

/* ---- The public surface ------------------------------------------------------- */

ludo_interp_status ludo_interp_create(const ludo_checked_program *program, const ludo_host *host,
                                      const ludo_host_constants *constants, ludo_interp **out) {
    *out = NULL;
    if (ludo_host_check(host) != LUDO_HOST_OK || ludo_constants_check(constants) != LUDO_HOST_OK) {
        return LUDO_INTERP_BAD_ARGUMENT;
    }
    ludo_arena arena = {0};
    ludo_interp *in = ludo_arena_alloc(&arena, sizeof *in);
    size_t nodes = program->ast.count;
    if (in == NULL) {
        ludo_arena_destroy(&arena);
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    *in = (ludo_interp){
        .ast = &program->ast, .facts = program->facts, .host = host, .constants = constants};
    in->executed = ludo_arena_alloc(&arena, nodes * sizeof *in->executed);
    in->globals = ludo_arena_alloc(&arena, nodes * sizeof *in->globals);
    in->arena = arena;
    in->into = &in->arena;
    if (in->executed == NULL || in->globals == NULL ||
        !ludo_instance_types_open(&in->instances, program, &in->arena)) {
        ludo_arena_destroy(&in->arena);
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    memset(in->executed, 0, nodes * sizeof *in->executed);
    in->program = &in->instances.program;
    memset(in->globals, 0, nodes * sizeof *in->globals);
    in->stack_low = ludo_stack_low();
    in->stack_end = ludo_stack_end(in->stack_low);
    if (load(in) == FLOW_STOP) {
        ludo_interp_status status = in->status;
        *out = in; /* a fault keeps the interpreter readable: fault and bits */
        return status;
    }
    *out = in;
    return LUDO_INTERP_OK;
}

void ludo_interp_destroy(ludo_interp *interp) {
    if (interp == NULL) {
        return;
    }
    for (store *it = interp->stores; it != NULL; it = it->next) {
        ludo_arena_destroy(&it->arena);
    }
    ludo_arena_destroy(&interp->turn);
    ludo_arena_destroy(&interp->retired);
    /* The interpreter lives in its own arena. */
    ludo_arena arena = interp->arena;
    ludo_arena_destroy(&arena);
}

static bool satisfies(ludo_interp *in, ludo_node_id decl, const ludo_type_id *type_args);

ludo_interp_status ludo_interp_call(ludo_interp *interp, const char *name, const ludo_value *args,
                                    size_t count, ludo_value *result) {
    return ludo_interp_call_instance(interp, name, NULL, 0, args, count, result);
}

ludo_interp_status ludo_interp_call_instance(ludo_interp *interp, const char *name,
                                             const ludo_type_id *type_args, size_t type_arg_count,
                                             const ludo_value *args, size_t count,
                                             ludo_value *result) {
    ludo_node_id decl = ludo_checked_lookup(interp->program, name, strlen(name));
    if (kind_of(interp, decl) != LUDO_AST_FN) {
        return LUDO_INTERP_UNCHECKED;
    }
    begin_run(interp);
    if (interp->facts[decl].state != LUDO_CHECK_CHECKED) {
        return LUDO_INTERP_UNCHECKED;
    }
    size_t generic_count = 0;
    for (ludo_node_id it = first(interp, child_of_kind(interp, decl, LUDO_AST_GENERIC_PARAMS));
         it != 0; it = next(interp, it)) {
        generic_count++;
    }
    if (type_args != NULL &&
        (type_arg_count != generic_count || !satisfies(interp, decl, type_args))) {
        return LUDO_INTERP_BAD_ARGUMENT; /* ch2 5.4, as a call site would be checked */
    }
    /* A caller outside the program has no static types to offer, so its
       arguments are injected by their own (ch2 9.11). */
    ludo_value *coerced = items(interp, count);
    if (count != 0 && coerced == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    ludo_node_id param = first(interp, child_of_kind(interp, decl, LUDO_AST_PARAMS));
    for (size_t i = 0; i < count; i++) {
        coerced[i] = args[i];
        const ludo_value *lender = args[i].kind == LUDO_VALUE_REF ? args[i].as.ref : NULL;
        if (param != 0 && lender != NULL &&
            tkind(interp, interp->facts[param].type) == LUDO_TYPE_VIEW &&
            lender->kind != LUDO_VALUE_VIEW) {
            ludo_value *view = items(interp, 1);
            if (view == NULL) {
                return LUDO_INTERP_OUT_OF_MEMORY;
            }
            *view = *lender;
            lend(interp->facts[param].type, view);
            coerced[i] = ludo_value_ref(view);
        }
        if (param != 0 && args[i].kind != LUDO_VALUE_REF &&
            coerce(interp, interp->facts[param].type, args[i].type, &coerced[i]) == FLOW_STOP) {
            return interp->status;
        }
        param = param != 0 ? next(interp, param) : 0;
    }
    return call(interp, decl, type_args, coerced, count, result) == FLOW_STOP ? interp->status
                                                                              : LUDO_INTERP_OK;
}

/* Each constraint of decl, with the arguments substituted, has an impl. */
static bool satisfies(ludo_interp *in, ludo_node_id decl, const ludo_type_id *type_args) {
    frame f = {.generics = child_of_kind(in, decl, LUDO_AST_GENERIC_PARAMS),
               .type_args = type_args};
    for (ludo_node_id param = first(in, f.generics); param != 0; param = next(in, param)) {
        for (ludo_node_id k = first(in, child_of_kind(in, param, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(in, k)) {
            if (in->facts[k].ref == LUDO_REF_DECL && find_impl(in, &f, k) == NULL) {
                return false;
            }
        }
    }
    return true;
}

/* The end of a turn, a faulted one included: its persists stay where it left
   them (ch5 6.2.3). A persist it marked is copied whole, so nothing in one
   reaches the turn's memory or shares another's; then what the turn allocated is
   given back. No view is lost: a frame's end with it, a persist holds none
   (ch3 6.3), and a top-level one that the frame uses reads a persist the frame
   never marks (ch5 2.6.1).

   With no memory for a copy, that persist and the turn's memory are kept as they
   are, and the next turn's end tries again. */
static void settle(ludo_interp *in) {
    bool settled = true;
    ludo_arena before = in->retired; /* held past the copies, which must not read it */
    in->retired = (ludo_arena){0};
    in->returned = unit();
    for (store *it = in->stores; it != NULL; it = it->next) {
        if (!it->marked) {
            continue;
        }
        ludo_arena fresh = {0};
        ludo_value moved;
        in->into = &fresh;
        if (!copy(in, &in->globals[it->decl], &moved)) {
            ludo_arena_destroy(&fresh);
            settled = false;
            continue;
        }
        in->globals[it->decl] = moved;
        ludo_arena_retire(&it->arena, &in->retired);
        it->arena = fresh;
        it->marked = false;
    }
    if (settled) {
        ludo_arena_retire(&in->turn, &in->retired);
    }
    ludo_arena_bury(&before);
    in->into = &in->arena;
}

static flow run_frame(ludo_interp *in, ludo_node_id decl) {
    /* The top level's slots, with the turn's own added past their end: the
       next turn starts from top again, so nothing this one binds survives. */
    frame f = in->top;
    ludo_node_id screen = first(in, child_of_kind(in, decl, LUDO_AST_PARAMS));
    ludo_node_id scratch = next(in, screen);
    ludo_value target = {.kind = LUDO_VALUE_HANDLE,
                         .type = in->facts[screen].type,
                         .as.handle = in->constants->screen};
    ludo_value arena = {.kind = LUDO_VALUE_HANDLE, .type = in->facts[scratch].type};
    if (!bind(in, &f, screen, target) || !bind(in, &f, scratch, arena)) {
        return stop(in, LUDO_INTERP_OUT_OF_MEMORY);
    }
    in->result_type = LUDO_TYPE_ID_OF(LUDO_TYPE_UNIT);
    return exec_block(in, &f, child_of_kind(in, decl, LUDO_AST_BLOCK));
}

ludo_interp_status ludo_interp_frame(ludo_interp *interp, const ludo_frame_input *input) {
    const ludo_module *entry = &interp->program->modules[interp->program->module_count - 1];
    ludo_node_id decl = child_of_kind(interp, entry->base + entry->file->ast.root, LUDO_AST_FRAME);
    if (decl == 0 || interp->facts[decl].state != LUDO_CHECK_CHECKED) {
        return LUDO_INTERP_UNCHECKED;
    }
    begin_run(interp);
    interp->frames++;
    interp->executed[decl] = true;
    interp->input = input;
    ludo_targets_begin(&interp->targets, interp->constants);
    interp->into = &interp->turn;
    flow result = run_frame(interp, decl);
    give_all_back(interp);
    interp->input = NULL;
    settle(interp);
    return result == FLOW_STOP ? interp->status : LUDO_INTERP_OK;
}

size_t ludo_interp_memory(const ludo_interp *interp) {
    size_t held = ludo_arena_size(&interp->arena) + ludo_arena_size(&interp->turn);
    for (const store *it = interp->stores; it != NULL; it = it->next) {
        held += ludo_arena_size(&it->arena);
    }
    return held;
}

ludo_interp_status ludo_interp_global(ludo_interp *interp, const char *name, ludo_value *out) {
    ludo_node_id decl = ludo_checked_lookup(interp->program, name, strlen(name));
    ludo_ast_kind kind = kind_of(interp, decl);
    if ((kind != LUDO_AST_CONST && kind != LUDO_AST_EXTERN_ITEM && kind != LUDO_AST_PERSIST) ||
        interp->facts[decl].state != LUDO_CHECK_CHECKED) {
        return LUDO_INTERP_UNCHECKED;
    }
    *out =
        kind == LUDO_AST_PERSIST ? ludo_value_ref(&interp->globals[decl]) : interp->globals[decl];
    return LUDO_INTERP_OK;
}

ludo_style ludo_program_style(const ludo_checked_program *program) {
    const ludo_module *entry = &program->modules[program->module_count - 1];
    const ludo_ast_node *nodes = program->ast.nodes;
    for (ludo_node_id it = nodes[entry->base + entry->file->ast.root].first_child; it != 0;
         it = nodes[it].next_sibling) {
        ludo_node_id call = nodes[it].kind == LUDO_AST_EXPR_STMT ? nodes[it].first_child : 0;
        ludo_node_id callee =
            call != 0 && nodes[call].kind == LUDO_AST_CALL ? nodes[call].first_child : 0;
        if (callee != 0 && program->facts[callee].ref == LUDO_REF_FACADE &&
            program->facts[callee].index == LUDO_FACADE_SET_CANVAS) {
            ludo_node_id style = nodes[callee].next_sibling;
            return style != 0 && program->facts[style].index == LUDO_VARIANT_SMOOTH
                       ? LUDO_STYLE_SMOOTH
                       : LUDO_STYLE_CRISP;
        }
    }
    return LUDO_STYLE_CRISP; /* ch6 4.2.2 */
}

bool ludo_program_reads_text(const ludo_checked_program *program) {
    for (ludo_node_id it = 1; it < program->ast.count; it++) {
        const ludo_node_fact *fact = &program->facts[it];
        if (fact->ref == LUDO_REF_FACADE && fact->index == LUDO_FACADE_TEXT) {
            return true;
        }
    }
    return false;
}

bool ludo_program_is_tool(const ludo_checked_program *program) {
    for (ludo_node_id it = 1; it < program->ast.count; it++) {
        if (program->ast.nodes[it].kind == LUDO_AST_EXTERN_ITEM &&
            program->types[program->facts[it].type].extern_class == LUDO_EXTERN_FOLDER) {
            return true;
        }
    }
    return false;
}

static ludo_node_id type_body(ludo_interp *in, const char *type_name, ludo_ast_kind kind) {
    ludo_node_id decl = ludo_checked_lookup(in->program, type_name, strlen(type_name));
    if (kind_of(in, decl) != LUDO_AST_TYPE_DECL || in->facts[decl].state != LUDO_CHECK_CHECKED) {
        return 0;
    }
    return child_of_kind(in, decl, kind);
}

static bool node_named(const ludo_interp *in, ludo_node_id id, const char *name) {
    size_t length = 0;
    const char *text = ludo_program_text(in->program, id, &length);
    return length == strlen(name) && memcmp(text, name, length) == 0;
}

ludo_interp_status ludo_interp_make_struct(ludo_interp *interp, const char *type_name,
                                           const char *const *fields, const ludo_value *values,
                                           size_t count, ludo_value *out) {
    ludo_node_id body = type_body(interp, type_name, LUDO_AST_STRUCT);
    if (body == 0) {
        return LUDO_INTERP_UNCHECKED;
    }
    size_t total = 0;
    for (ludo_node_id it = first(interp, body); it != 0; it = next(interp, it)) {
        total++;
    }
    ludo_value *made = items(interp, total);
    if (total != 0 && made == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    size_t used = 0;
    size_t index = 0;
    for (ludo_node_id field = first(interp, body); field != 0;
         field = next(interp, field), index++) {
        for (size_t i = 0; i < count; i++) {
            if (node_named(interp, field, fields[i])) {
                made[index] = values[i];
                used++;
            }
        }
    }
    if (used != count) {
        return LUDO_INTERP_BAD_ARGUMENT;
    }
    interp->status = LUDO_INTERP_OK;
    if (fill_defaults(interp, body, made) == FLOW_STOP) {
        return interp->status;
    }
    ludo_node_id decl = ludo_checked_lookup(interp->program, type_name, strlen(type_name));
    *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                        .type = interp->facts[decl].type,
                        .count = total,
                        .items = made};
    return LUDO_INTERP_OK;
}

ludo_interp_status ludo_interp_make_variant(ludo_interp *interp, const char *type_name,
                                            const char *variant, const ludo_value *payload,
                                            size_t count, ludo_value *out) {
    ludo_node_id body = type_body(interp, type_name, LUDO_AST_ENUM);
    uint32_t tag = 0;
    for (ludo_node_id it = first(interp, body); it != 0; it = next(interp, it), tag++) {
        if (!node_named(interp, it, variant)) {
            continue;
        }
        size_t arity = 0;
        for (ludo_node_id p = first(interp, it); p != 0; p = next(interp, p)) {
            arity++;
        }
        if (arity != count) {
            return LUDO_INTERP_BAD_ARGUMENT;
        }
        ludo_value *made = items(interp, count);
        if (count != 0 && made == NULL) {
            return LUDO_INTERP_OUT_OF_MEMORY;
        }
        if (count != 0) {
            memcpy(made, payload, count * sizeof *made);
        }
        ludo_node_id decl = ludo_checked_lookup(interp->program, type_name, strlen(type_name));
        *out = (ludo_value){.kind = LUDO_VALUE_AGGREGATE,
                            .type = interp->facts[decl].type,
                            .tag = tag,
                            .count = count,
                            .items = made};
        return LUDO_INTERP_OK;
    }
    return body == 0 ? LUDO_INTERP_UNCHECKED : LUDO_INTERP_BAD_ARGUMENT;
}

static ludo_interp_status make_items(ludo_interp *interp, ludo_value_kind kind,
                                     const ludo_value *values, size_t count, ludo_value *out) {
    ludo_value *made = items(interp, count);
    if (count != 0 && made == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    for (size_t i = 0; i < count; i++) {
        if (!copy(interp, &values[i], &made[i])) {
            return LUDO_INTERP_OUT_OF_MEMORY;
        }
    }
    *out = (ludo_value){.kind = kind, .count = count, .items = made};
    return LUDO_INTERP_OK;
}

ludo_interp_status ludo_interp_make_view(ludo_interp *interp, const ludo_value *values,
                                         size_t count, ludo_value *out) {
    return make_items(interp, LUDO_VALUE_VIEW, values, count, out);
}

ludo_interp_status ludo_interp_make_list(ludo_interp *interp, const ludo_value *values,
                                         size_t count, ludo_value *out) {
    return make_items(interp, LUDO_VALUE_LIST, values, count, out);
}

ludo_interp_status ludo_interp_function(ludo_interp *interp, const char *name, ludo_value *out) {
    ludo_node_id decl = ludo_checked_lookup(interp->program, name, strlen(name));
    if (kind_of(interp, decl) != LUDO_AST_FN) {
        return LUDO_INTERP_UNCHECKED;
    }
    *out = (ludo_value){.kind = LUDO_VALUE_FN, .type = interp->facts[decl].type, .as.fn = decl};
    return LUDO_INTERP_OK;
}

const bool *ludo_interp_executed(const ludo_interp *interp) { return interp->executed; }

ludo_node_id ludo_interp_host_call(const ludo_interp *interp) { return interp->host_call; }

ludo_fault ludo_interp_fault(const ludo_interp *interp) { return interp->fault.kind; }

ludo_node_id ludo_interp_fault_node(const ludo_interp *interp) { return interp->fault.node; }

ludo_node_id ludo_interp_fault_message(const ludo_interp *interp) { return interp->fault.message; }

bool ludo_interp_fault_report(ludo_interp *interp, ludo_diagnostic *out) {
    return interp->fault.kind != LUDO_FAULT_NONE &&
           ludo_fault_diagnose(interp->program, interp->constants, &interp->fault, interp->frames,
                               &interp->arena, out);
}
