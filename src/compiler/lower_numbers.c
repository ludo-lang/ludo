/* Numbers, bools and vec2: arithmetic (ch2 2.5, 8.3, 16), comparison and the word operators. */
#include "lower.h"

enum { COMPONENT = 4, COMPONENTS = 2 }; /* a vec2 is two f32 (ch6 3.2) */

static ir_temp load(lowering *l, ir_type type, ir_address at) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = type, .at = at});
}

static void store(lowering *l, ir_type type, ir_address at, ir_temp value) {
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_STORE, .type = type, .at = at, .a = value});
}

/* ---- One operation on two scalars ------------------------------------------------------- */

static ir_op op_for(ludo_token_kind token) {
    return token == LUDO_TOK_PLUS    ? IR_ADD
           : token == LUDO_TOK_MINUS ? IR_SUBTRACT
           : token == LUDO_TOK_STAR  ? IR_MULTIPLY
                                     : IR_DIVIDE;
}

static ir_temp float_arithmetic(lowering *l, ludo_token_kind token, ir_type type, ir_temp a,
                                ir_temp b) {
    if (token == LUDO_TOK_PERCENT) {
        const ir_temp args[] = {a, b};
        return ludo_lower_support(l, type == IR_F32 ? SUPPORT_FMOD_32 : SUPPORT_FMOD_64, type, args,
                                  2);
    }
    return ludo_lower_emit(l, (ir_instruction){.op = op_for(token), .type = type, .a = a, .b = b});
}

/* node is what a fault is blamed on: the operation, or the compound assignment. */
static ir_temp arithmetic(lowering *l, ludo_node_id node, ludo_token_kind token, ir_type type,
                          ir_temp a, ir_temp b) {
    if (ludo_ir_is_float(type)) {
        return float_arithmetic(l, token, type, a, b);
    }
    if (token != LUDO_TOK_PLUS && token != LUDO_TOK_MINUS && token != LUDO_TOK_STAR) {
        const char *name = ludo_token_kind_name(token);
        return ludo_lower_refuse_named(l, node, "the integer operator ", name, strlen(name));
    }
    const bool is_signed = ludo_ir_is_signed(type);
    const ir_fault overflow = {.kind = LUDO_FAULT_OVERFLOW,
                               .node = node,
                               .operation = token,
                               .value_count = 2,
                               .names = {"left", "right"},
                               .is_signed = {is_signed, is_signed}};
    const ir_temp values[] = {a, b};
    return ludo_lower_emit(l, (ir_instruction){.op = op_for(token),
                                               .type = type,
                                               .a = a,
                                               .b = b,
                                               .label = ludo_lower_fault(l, &overflow, values)});
}

/* ---- vec2 (ch2 16.1): + and - by component, and * by an f32 on the right ---------------- */

/* right is the f32, or 0 where right_at has the other vec2. */
static void vec2_arithmetic(lowering *l, ludo_token_kind token, ir_address left, ir_temp right,
                            ir_address right_at, ir_address to) {
    for (uint32_t i = 0; i < COMPONENTS; i++) {
        const ir_temp a = load(l, IR_F32, ludo_ir_offset(left, i * COMPONENT));
        const ir_temp b =
            right != 0 ? right : load(l, IR_F32, ludo_ir_offset(right_at, i * COMPONENT));
        store(l, IR_F32, ludo_ir_offset(to, i * COMPONENT),
              float_arithmetic(l, token, IR_F32, a, b));
    }
}

void ludo_lower_compound(lowering *l, ludo_node_id id, ir_address at, ludo_type_id type,
                         ir_temp right, ir_address right_at) {
    static const ludo_token_kind operators[] = {LUDO_TOK_PLUS, LUDO_TOK_MINUS, LUDO_TOK_STAR,
                                                LUDO_TOK_SLASH, LUDO_TOK_PERCENT};
    const ludo_token_kind token =
        operators[(size_t)ludo_lower_token(l, id) - (size_t)LUDO_TOK_PLUS_EQ];
    const layout of = ludo_lower_layout(l, type, id);
    if (of.scalar == IR_NONE) {
        vec2_arithmetic(l, token, at, right, right_at, at);
        return;
    }
    const ir_temp left = load(l, of.scalar, at);
    store(l, of.scalar, at, arithmetic(l, id, token, of.scalar, left, right));
}

/* ---- Operators -------------------------------------------------------------------------- */

static bool compares(ludo_token_kind token, ir_comparison *out) {
    static const struct {
        ludo_token_kind token;
        ir_comparison comparison;
    } rows[] = {{LUDO_TOK_EQ_EQ, IR_EQUAL}, {LUDO_TOK_BANG_EQ, IR_NOT_EQUAL},
                {LUDO_TOK_LT, IR_LESS},     {LUDO_TOK_LT_EQ, IR_LESS_EQUAL},
                {LUDO_TOK_GT, IR_GREATER},  {LUDO_TOK_GT_EQ, IR_GREATER_EQUAL}};
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        if (rows[i].token == token) {
            *out = rows[i].comparison;
            return true;
        }
    }
    return false;
}

/* The right side runs only when the left one has not decided. */
static ir_temp short_circuit(lowering *l, ludo_node_id left, ludo_token_kind token) {
    const ir_label done = ludo_lower_label(l);
    const ir_temp result = ludo_lower_emit(
        l, (ir_instruction){.op = IR_COPY, .type = IR_BOOL, .a = ludo_lower_scalar(l, left)});
    ludo_lower_jump(l, token == LUDO_TOK_KW_OR ? IR_JUMP_IF : IR_JUMP_UNLESS, result, done);
    const ir_temp right = ludo_lower_scalar(l, ludo_lower_next(l, left));
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_COPY, .type = IR_BOOL, .to = result, .a = right});
    ludo_lower_place_label(l, done);
    return result;
}

static ir_temp vec2_binary(lowering *l, ludo_node_id left, ludo_token_kind token, layout of,
                           ir_address to) {
    const ludo_node_id right = ludo_lower_next(l, left);
    const ludo_type_id right_type = ludo_lower_type_of(l, right);
    const layout right_of = ludo_lower_layout(l, right_type, right);
    const ir_address left_at = ludo_lower_slot(l, of);
    const ir_address right_at =
        right_of.scalar == IR_NONE ? ludo_lower_slot(l, right_of) : (ir_address){0};
    (void)ludo_lower_expr(l, left, left_at);
    const ir_temp scale = ludo_lower_expr(l, right, right_at);
    vec2_arithmetic(l, token, left_at, scale, right_at, to);
    return 0;
}

ir_temp ludo_lower_binary(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id left = ludo_lower_first(l, id);
    const ludo_node_id right = ludo_lower_next(l, left);
    const ludo_token_kind token = ludo_lower_token(l, id);
    const ludo_type *base = ludo_lower_base(l, ludo_lower_type_of(l, left));
    const layout of = ludo_lower_layout(l, ludo_lower_type_of(l, left), left);
    ir_comparison comparison = IR_EQUAL;
    if (token == LUDO_TOK_KW_AND || token == LUDO_TOK_KW_OR) {
        return base->kind == LUDO_TYPE_BOOL ? short_circuit(l, left, token)
                                            : ludo_lower_refuse_node(l, id);
    }
    if (compares(token, &comparison)) {
        if (of.scalar == IR_NONE) {
            return ludo_lower_refuse_node(l, id);
        }
        const ir_temp a = ludo_lower_scalar(l, left);
        const ir_temp b = ludo_lower_scalar(l, right);
        return ludo_lower_emit(
            l, (ir_instruction){
                   .op = IR_COMPARE, .type = of.scalar, .comparison = comparison, .a = a, .b = b});
    }
    if (base->kind == LUDO_TYPE_VEC2) {
        return vec2_binary(l, left, token, of, to);
    }
    if (of.scalar == IR_NONE) {
        return ludo_lower_refuse_node(l, id);
    }
    const ir_temp a = ludo_lower_scalar(l, left);
    const ir_temp b = ludo_lower_scalar(l, right);
    return arithmetic(l, id, token, of.scalar, a, b);
}

static ir_temp negate(lowering *l, ir_type type, ir_temp value) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_NEGATE, .type = type, .a = value});
}

static ir_temp negate_integer(lowering *l, ludo_node_id id, ludo_node_id operand, ir_type type) {
    if (ludo_lower_kind(l, operand) == LUDO_AST_LITERAL) {
        size_t length = 0;
        const char *text = ludo_program_text(l->program, operand, &length);
        uint64_t value = 0;
        (void)ludo_literal_integer(text, length, &value);
        return ludo_lower_const(l, type, 0 - value); /* ch1 3.2.1: in range, the least included */
    }
    const ir_fault overflow = {.kind = LUDO_FAULT_OVERFLOW,
                               .node = id,
                               .operation = LUDO_TOK_MINUS,
                               .value_count = 1,
                               .names = {"operand"},
                               .is_signed = {ludo_ir_is_signed(type)}};
    const ir_temp value = ludo_lower_scalar(l, operand);
    const ir_temp zero = ludo_lower_const(l, type, 0);
    return ludo_lower_emit(l, (ir_instruction){.op = IR_SUBTRACT,
                                               .type = type,
                                               .a = zero,
                                               .b = value,
                                               .label = ludo_lower_fault(l, &overflow, &value)});
}

ir_temp ludo_lower_unary(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id operand = ludo_lower_first(l, id);
    const ludo_token_kind token = ludo_lower_token(l, id);
    const layout of = ludo_lower_layout(l, ludo_lower_type_of(l, operand), operand);
    if (token == LUDO_TOK_KW_NOT) {
        return ludo_lower_emit(
            l, (ir_instruction){.op = IR_NOT, .type = IR_BOOL, .a = ludo_lower_scalar(l, operand)});
    }
    if (token != LUDO_TOK_MINUS) {
        return ludo_lower_refuse_node(l, id);
    }
    if (of.scalar == IR_NONE) { /* a vec2 */
        const ir_address at = ludo_lower_slot(l, of);
        (void)ludo_lower_expr(l, operand, at);
        for (uint32_t i = 0; i < COMPONENTS; i++) {
            const ir_temp value = load(l, IR_F32, ludo_ir_offset(at, i * COMPONENT));
            store(l, IR_F32, ludo_ir_offset(to, i * COMPONENT), negate(l, IR_F32, value));
        }
        return 0;
    }
    return ludo_ir_is_float(of.scalar) ? negate(l, of.scalar, ludo_lower_scalar(l, operand))
                                       : negate_integer(l, id, operand, of.scalar);
}
