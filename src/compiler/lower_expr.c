/* The dispatch over expressions, and what most of them share: places, literals and the
   conversions the checker lets be implied. */
#include "lower.h"

/* ---- Literals (ch1 3) ------------------------------------------------------------------- */

static ir_temp number_literal(lowering *l, ludo_node_id id, ir_type type) {
    size_t length = 0;
    const char *text = ludo_program_text(l->program, id, &length);
    const bool written_as_float = ludo_lower_token(l, id) == LUDO_TOK_FLOAT;
    uint64_t whole = 0;
    if (!written_as_float) {
        (void)ludo_literal_integer(text, length, &whole);
    }
    if (!ludo_ir_is_float(type)) {
        return ludo_lower_const(l, type, whole);
    }
    const double value = written_as_float ? ludo_literal_float(text, length) : (double)whole;
    return ludo_lower_const(l, type,
                            type == IR_F32 ? ludo_f32_cell((float)value) : ludo_f64_cell(value));
}

/* A string is a view of the literal's bytes. */
static void string_literal(lowering *l, ludo_node_id id, ir_address to) {
    size_t length = 0;
    const char *text = ludo_program_text(l->program, id, &length);
    ir_program *out = l->out;
    if (length > out->literal_capacity - out->literal_size) {
        const size_t capacity = (out->literal_size + length) * 2;
        uint8_t *wider = ludo_arena_alloc(l->arena, capacity);
        if (wider == NULL) {
            l->no_memory = true;
            return;
        }
        if (out->literal_size != 0) {
            memcpy(wider, out->literals, out->literal_size);
        }
        out->literals = wider;
        out->literal_capacity = capacity;
    }
    const ir_address at = {.base = IR_AT_LITERAL, .offset = (uint32_t)out->literal_size};
    const size_t count = ludo_literal_string(text, length, out->literals + out->literal_size);
    out->literal_size += count;
    const ir_temp items = ludo_lower_emit(l, (ir_instruction){.op = IR_ADDRESS_OF, .at = at});
    const ir_temp size = ludo_lower_const(l, IR_U64, count);
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_STORE, .type = IR_ADDRESS, .at = to, .a = items});
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_STORE,
                            .type = IR_U64,
                            .at = ludo_ir_offset(to, (uint32_t)offsetof(support_view, count)),
                            .a = size});
}

static ir_temp lower_literal(lowering *l, ludo_node_id id, ir_type type, ir_address to) {
    const ludo_token_kind token = ludo_lower_token(l, id);
    if (token == LUDO_TOK_KW_TRUE || token == LUDO_TOK_KW_FALSE) {
        return ludo_lower_const(l, IR_BOOL, token == LUDO_TOK_KW_TRUE ? 1 : 0);
    }
    if (token == LUDO_TOK_STRING) {
        string_literal(l, id, to);
        return 0;
    }
    return token == LUDO_TOK_INT || token == LUDO_TOK_FLOAT ? number_literal(l, id, type)
                                                            : ludo_lower_refuse_node(l, id);
}

/* ---- Places ----------------------------------------------------------------------------- */

/* Whether an expression names memory. The rest have to be evaluated first. */
static bool names_a_place(const lowering *l, ludo_node_id id) {
    const ludo_node_fact *fact = &l->facts[id];
    return fact->ref == LUDO_REF_LOCAL || fact->ref == LUDO_REF_COMPONENT ||
           (fact->ref == LUDO_REF_DECL && ludo_lower_kind(l, fact->target) != LUDO_AST_FN);
}

ir_address ludo_lower_place(lowering *l, ludo_node_id id) {
    const ludo_node_fact *fact = &l->facts[id];
    const ludo_ast_kind kind = ludo_lower_kind(l, id);
    if (kind == LUDO_AST_MARK || kind == LUDO_AST_GROUP) {
        return ludo_lower_place(l, ludo_lower_first(l, id));
    }
    if (!names_a_place(l, id)) {
        const ludo_type_id type = ludo_lower_type_of(l, id);
        const ir_address made = ludo_lower_slot(l, ludo_lower_layout(l, type, id));
        ludo_lower_into(l, id, type, made);
        return made;
    }
    if (fact->ref == LUDO_REF_COMPONENT) {
        const layout of = ludo_lower_layout(l, ludo_lower_type_of(l, id), id);
        return ludo_ir_offset(ludo_lower_place(l, ludo_lower_first(l, id)), fact->index * of.size);
    }
    if (ludo_lower_kind(l, fact->target) == LUDO_AST_CONST) {
        return ludo_lower_constant(l, fact->target);
    }
    if (l->places[fact->target].base == IR_AT_NOTHING) {
        (void)ludo_lower_refuse_node(l, id);
    }
    return l->places[fact->target];
}

/* What a place holds, copied out of it. */
static ir_temp read_place(lowering *l, ludo_node_id id, layout of, ir_address to) {
    const ir_address at = ludo_lower_place(l, id);
    if (of.scalar != IR_NONE) {
        return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = of.scalar, .at = at});
    }
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_COPY_BYTES, .at = to, .from = at, .bits = of.size});
    return 0;
}

/* ---- The dispatch ----------------------------------------------------------------------- */

static ir_temp lower_member(lowering *l, ludo_node_id id, layout of, ir_address to) {
    const ludo_node_fact *fact = &l->facts[id];
    if (fact->ref == LUDO_REF_FACADE_VARIANT) {
        return ludo_lower_const(l, of.scalar, fact->index);
    }
    return fact->ref == LUDO_REF_FACADE_VALUE ? ludo_lower_facade_value(l, id, to)
                                              : ludo_lower_refuse_node(l, id);
}

static ir_temp dispatch(lowering *l, ludo_node_id id, layout of, ir_address to) {
    const ludo_ast_kind kind = ludo_lower_kind(l, id);
    if (kind == LUDO_AST_GROUP || kind == LUDO_AST_MARK) {
        return ludo_lower_expr(l, ludo_lower_first(l, id), to);
    }
    if ((kind == LUDO_AST_IDENT || kind == LUDO_AST_MEMBER) && names_a_place(l, id)) {
        return read_place(l, id, of, to);
    }
    if (kind == LUDO_AST_LITERAL) {
        return lower_literal(l, id, of.scalar, to);
    }
    if (kind == LUDO_AST_BINARY) {
        return ludo_lower_binary(l, id, to);
    }
    if (kind == LUDO_AST_UNARY) {
        return ludo_lower_unary(l, id, to);
    }
    if (kind == LUDO_AST_CAST) {
        return ludo_lower_cast(l, id, to);
    }
    if (kind == LUDO_AST_CALL) {
        return ludo_lower_call(l, id, to);
    }
    if (kind == LUDO_AST_MEMBER) {
        return lower_member(l, id, of, to);
    }
    if (kind == LUDO_AST_AGGREGATE &&
        ludo_lower_base(l, ludo_lower_type_of(l, id))->kind == LUDO_TYPE_FACADE) {
        return ludo_lower_facade_struct(l, id, to);
    }
    if (kind == LUDO_AST_IDENT && l->facts[id].ref == LUDO_REF_DECL) {
        return ludo_lower_refuse(l, id, "a function as a value");
    }
    return ludo_lower_refuse_node(l, id);
}

ir_temp ludo_lower_expr(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id before = l->node;
    l->node = id;
    const layout of = ludo_lower_layout(l, ludo_lower_type_of(l, id), id);
    const ir_temp result = l->refused == NULL ? dispatch(l, id, of, to) : 0;
    l->node = before;
    return result;
}

ir_temp ludo_lower_scalar(lowering *l, ludo_node_id id) {
    return ludo_lower_expr(l, id, (ir_address){0});
}

/* ---- Where a type is expected ----------------------------------------------------------- */

/* ch6 4.3.8.1: a Color is a Paint without a wrapper. */
static void colour_as_paint(lowering *l, ludo_node_id id, ir_address to) {
    const ir_temp colour = ludo_lower_scalar(l, id);
    const ir_temp kind = ludo_lower_const(l, IR_U32, LUDO_PAINT_COLOR);
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_STORE,
                            .type = IR_U32,
                            .at = ludo_ir_offset(to, (uint32_t)offsetof(support_paint, kind)),
                            .a = kind});
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_STORE,
                            .type = IR_U32,
                            .at = ludo_ir_offset(to, (uint32_t)offsetof(support_paint, value)),
                            .a = colour});
}

ir_temp ludo_lower_as(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to) {
    const ludo_type_id from = ludo_lower_type_of(l, id);
    if (from == want) {
        return ludo_lower_expr(l, id, to);
    }
    const ludo_type *a = &l->program->types[from];
    const ludo_type *b = &l->program->types[want];
    if (a->kind == LUDO_TYPE_FACADE && a->facade == LUDO_FACADE_COLOR &&
        b->kind == LUDO_TYPE_FACADE && b->facade == LUDO_FACADE_PAINT) {
        colour_as_paint(l, id, to);
        return 0;
    }
    /* Refuses the wanted type, when that is what is not built yet. */
    (void)ludo_lower_layout(l, want, id);
    (void)ludo_lower_layout(l, from, id);
    return ludo_lower_refuse(l, id, "this conversion");
}

void ludo_lower_into(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to) {
    const layout of = ludo_lower_layout(l, want, id);
    const ir_temp value = ludo_lower_as(l, id, want, to);
    if (of.scalar != IR_NONE) {
        (void)ludo_lower_emit(
            l, (ir_instruction){.op = IR_STORE, .type = of.scalar, .at = to, .a = value});
    }
}

void ludo_lower_effect(lowering *l, ludo_node_id id) {
    const layout of = ludo_lower_layout(l, ludo_lower_type_of(l, id), id);
    (void)ludo_lower_expr(
        l, id, of.scalar == IR_NONE && of.size != 0 ? ludo_lower_slot(l, of) : (ir_address){0});
}
