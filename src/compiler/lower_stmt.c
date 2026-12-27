/* Statements (ch1 6). A new kind is a case in ludo_lower_statement. */
#include "lower.h"

void ludo_lower_block(lowering *l, ludo_node_id block) {
    for (ludo_node_id it = ludo_lower_first(l, block); it != 0; it = ludo_lower_next(l, it)) {
        ludo_lower_statement(l, it);
    }
}

/* `a, _, c := f()`: what f returned is taken apart whole, one name for each value (ch3 14.3). */
static void take_apart(lowering *l, ludo_node_id names, ludo_node_id value) {
    const ludo_type_id type = ludo_lower_type_of(l, value);
    const ir_address at = ludo_lower_place(l, value);
    const ludo_type *group = &l->program->types[type];
    if (group->kind != LUDO_TYPE_GROUP) {
        (void)ludo_lower_refuse_node(l, names);
        return;
    }
    size_t i = 0;
    for (ludo_node_id it = ludo_lower_first(l, names); it != 0 && i < group->param_count;
         it = ludo_lower_next(l, it), i++) {
        const ludo_type_id one = ludo_lower_concrete(l, group->params[i]);
        const uint32_t offset = ludo_lower_member_offset(l, type, i, value);
        if (ludo_lower_kind(l, it) != LUDO_AST_DISCARD) {
            ludo_lower_copy(l, one, ludo_lower_bind(l, it, one), ludo_ir_offset(at, offset), it);
        }
    }
}

static void lower_let(lowering *l, ludo_node_id id) {
    const ludo_node_id bindings = ludo_lower_first(l, id);
    const ludo_node_id name = ludo_lower_first(l, bindings);
    ludo_node_id value = ludo_lower_next(l, bindings);
    ludo_type_id type = ludo_lower_type_of(l, value);
    if (ludo_lower_next(l, value) != 0) { /* a declared type, and then the value */
        value = ludo_lower_next(l, value);
    }
    if (ludo_lower_next(l, name) != 0) {
        take_apart(l, bindings, value);
        return;
    }
    if (ludo_lower_kind(l, name) == LUDO_AST_DISCARD) {
        ludo_lower_effect(l, value);
        return;
    }
    /* Its memory is new, so the value may be made in it. */
    ludo_lower_into(l, value, type, ludo_lower_bind(l, name, type));
}

/* The right side first, then the place, and then the write. */
static void lower_assign(lowering *l, ludo_node_id id) {
    const ludo_node_id target = ludo_lower_first(l, id);
    const ludo_node_id value = ludo_lower_next(l, target);
    if (ludo_lower_kind(l, target) == LUDO_AST_DISCARD) {
        ludo_lower_effect(l, value);
        return;
    }
    const bool compound = ludo_lower_kind(l, id) == LUDO_AST_COMPOUND_ASSIGN;
    const ludo_type_id type = ludo_lower_type_of(l, target);
    const ludo_type_id from = compound ? ludo_lower_type_of(l, value) : type;
    const layout of = ludo_lower_layout(l, from, value);
    ir_address made = {0};
    if (of.scalar == IR_NONE) {
        made = ludo_lower_slot(l, of); /* the value may read what the target names */
    }
    const ir_temp temp = ludo_lower_as(l, value, from, made);
    const ir_address at = ludo_lower_place(l, target);
    if (compound) {
        ludo_lower_compound(l, id, at, type, temp, made);
    } else if (of.scalar != IR_NONE) {
        (void)ludo_lower_emit(
            l, (ir_instruction){.op = IR_STORE, .type = of.scalar, .at = at, .a = temp});
    } else {
        (void)ludo_lower_emit(
            l, (ir_instruction){.op = IR_COPY_BYTES, .at = at, .from = made, .bits = of.size});
    }
}

/* ch6 12.2.6: the one call that never comes back, so it stands where a value of any type does. */
static bool panics(const lowering *l, ludo_node_id value) {
    return ludo_lower_kind(l, value) == LUDO_AST_CALL &&
           l->facts[ludo_lower_first(l, value)].ref == LUDO_REF_PANIC;
}

/* `return a, b`: each into its place in the group. */
static void return_several(lowering *l, ludo_node_id value) {
    const ludo_type *group = &l->program->types[l->fn->result];
    for (size_t i = 0; value != 0 && i < group->param_count;
         value = ludo_lower_next(l, value), i++) {
        const uint32_t offset = ludo_lower_member_offset(l, l->fn->result, i, value);
        ludo_lower_into(
            l, value, ludo_lower_concrete(l, group->params[i]),
            (ir_address){.base = IR_AT_TEMP, .which = l->fn->result_at, .offset = offset});
    }
}

/* A `return` or a tail. */
static void lower_return(lowering *l, ludo_node_id id) {
    const ludo_node_id value = ludo_lower_first(l, id);
    const layout result = ludo_lower_layout(l, l->fn->result, id);
    ir_temp temp = 0;
    if (value != 0 && ludo_lower_next(l, value) != 0) {
        return_several(l, value);
    } else if (value != 0 && (result.size == 0 || panics(l, value))) {
        ludo_lower_effect(l, value);
    } else if (value != 0) {
        temp = ludo_lower_as(l, value, l->fn->result,
                             (ir_address){.base = IR_AT_TEMP, .which = l->fn->result_at});
    }
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_RETURN, .type = result.scalar, .a = temp});
}

ir_temp ludo_lower_condition(lowering *l, ludo_node_id id) {
    return ludo_lower_kind(l, id) == LUDO_AST_BIND_CONDITION ? ludo_lower_refuse_node(l, id)
                                                             : ludo_lower_scalar(l, id);
}

static void lower_if(lowering *l, ludo_node_id id) {
    const ir_label done = ludo_lower_label(l);
    for (ludo_node_id branch = ludo_lower_first(l, id); branch != 0;
         branch = ludo_lower_next(l, branch)) {
        const ludo_node_id head = ludo_lower_first(l, branch);
        if (ludo_lower_kind(l, head) == LUDO_AST_BLOCK) { /* `else` */
            ludo_lower_block(l, head);
            break;
        }
        const ir_label otherwise = ludo_lower_label(l);
        ludo_lower_jump(l, IR_JUMP_UNLESS, ludo_lower_condition(l, head), otherwise);
        ludo_lower_block(l, ludo_lower_next(l, head));
        ludo_lower_jump(l, IR_JUMP, 0, done);
        ludo_lower_place_label(l, otherwise);
    }
    ludo_lower_place_label(l, done);
}

/* ch1 6.13: `if` runs it when true, `unless` when false. */
static void lower_modifier(lowering *l, ludo_node_id id) {
    const ludo_node_id statement = ludo_lower_first(l, id);
    const ir_label done = ludo_lower_label(l);
    const ir_temp holds = ludo_lower_condition(l, ludo_lower_next(l, statement));
    ludo_lower_jump(l, ludo_lower_token(l, id) == LUDO_TOK_KW_IF ? IR_JUMP_UNLESS : IR_JUMP_IF,
                    holds, done);
    ludo_lower_statement(l, statement);
    ludo_lower_place_label(l, done);
}

void ludo_lower_statement(lowering *l, ludo_node_id id) {
    const ludo_node_id before = l->node;
    const ludo_ast_kind kind = ludo_lower_kind(l, id);
    l->node = id;
    if (kind == LUDO_AST_LET) {
        lower_let(l, id);
    } else if (kind == LUDO_AST_ASSIGN || kind == LUDO_AST_COMPOUND_ASSIGN) {
        lower_assign(l, id);
    } else if (kind == LUDO_AST_EXPR_STMT) {
        ludo_lower_effect(l, ludo_lower_first(l, id));
    } else if (kind == LUDO_AST_TAIL || kind == LUDO_AST_RETURN) {
        lower_return(l, id);
    } else if (kind == LUDO_AST_IF) {
        lower_if(l, id);
    } else if (kind == LUDO_AST_MODIFIER) {
        lower_modifier(l, id);
    } else if (kind == LUDO_AST_WHILE) {
        ludo_lower_while(l, id);
    } else if (kind == LUDO_AST_FOR) {
        ludo_lower_for(l, id);
    } else if (kind == LUDO_AST_MATCH) {
        ludo_lower_match(l, id);
    } else if (kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE) {
        ludo_lower_leave_turn(l, id);
    } else {
        (void)ludo_lower_refuse_node(l, id);
    }
    l->node = before;
}
