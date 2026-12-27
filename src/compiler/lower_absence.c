/* Absence and failure (ch2 9, 10): `?T` and `T rescue E`. Both lie as a tag, which is a bool, and
   then what it says is there. */
#include "lower.h"

/* What is there, once the tag is known. */
static ir_address held_in(lowering *l, ludo_type_id type, ir_address at, ludo_node_id node) {
    return ludo_ir_offset(at, ludo_lower_held_offset(l, type, node));
}

static ir_temp read_tag(lowering *l, ir_address at) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = IR_BOOL, .at = at});
}

static void write_tag(lowering *l, ir_address at, ir_temp tag) {
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_STORE, .type = IR_BOOL, .at = at, .a = tag});
}

/* ---- Making one ------------------------------------------------------------------------- */

/* The static type decides, and in a generic body that is the parameter: a T that stands for the
   error set is a success all the same. So the fact is read as the checker left it. */
void ludo_lower_wrapped(lowering *l, ludo_node_id id, ludo_type_id want, ir_address to) {
    const ludo_type *t = ludo_lower_shape(l, want);
    const bool may_fail = t->kind == LUDO_TYPE_FALLIBLE;
    const bool fails = may_fail && l->facts[id].type == t->error;
    ludo_lower_into(l, id, fails ? t->error : t->inner, held_in(l, want, to, id));
    write_tag(l, to, ludo_lower_const(l, IR_BOOL, !may_fail || fails ? 1 : 0));
}

void ludo_lower_optional(lowering *l, ludo_node_id id, ir_address to) {
    const bool is_there = ludo_lower_kind(l, id) == LUDO_AST_CALL;
    const ludo_type_id type = ludo_lower_type_of(l, id);
    if (is_there) {
        ludo_lower_into(l, ludo_lower_first_argument(l, id), ludo_lower_shape(l, type)->inner,
                        held_in(l, type, to, id));
    }
    write_tag(l, to, ludo_lower_const(l, IR_BOOL, is_there ? 1 : 0));
}

/* ---- Taking one apart ------------------------------------------------------------------- */

/* `rescue return`: the same error, in what this function returns. One that returns nothing only
   leaves (ch2 10.8.1). */
static void propagate(lowering *l, ludo_type_id error, ir_address from, ludo_node_id node) {
    if (ludo_lower_shape(l, l->fn->result)->kind == LUDO_TYPE_FALLIBLE) {
        const ir_address to = {.base = IR_AT_TEMP, .which = l->fn->result_at};
        ludo_lower_copy(l, error, held_in(l, l->fn->result, to, node), from, node);
        write_tag(l, to, ludo_lower_const(l, IR_BOOL, 1));
    }
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_RETURN});
}

/* A tail of `rescue` that yields nothing, because it leaves. error is where the error is. */
static bool leaves(lowering *l, ludo_node_id tail, ludo_type_id error, ir_address from) {
    const ludo_ast_kind kind = ludo_lower_kind(l, tail);
    if (kind == LUDO_AST_RETURN) {
        propagate(l, error, from, tail);
    } else if (kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE) {
        ludo_lower_leave_turn(l, tail);
    } else if (kind == LUDO_AST_HANDLER) {
        ludo_lower_copy(l, error, ludo_lower_bind(l, tail, error), from, tail);
        ludo_lower_block(l, ludo_lower_first(l, tail));
    } else {
        return false;
    }
    return true;
}

ir_temp ludo_lower_fallback(lowering *l, ludo_node_id id, ir_address to) {
    const bool rescues = ludo_lower_kind(l, id) == LUDO_AST_RESCUE;
    const ludo_node_id operand = ludo_lower_first(l, id);
    const ludo_node_id tail = ludo_lower_next(l, operand);
    const ludo_type_id type = ludo_lower_type_of(l, operand);
    const ludo_type_id inner = ludo_lower_type_of(l, id);
    const layout of = ludo_lower_layout(l, inner, id);
    const ir_address at = ludo_lower_place(l, operand);
    const ir_address held = held_in(l, type, at, id);
    const ir_label otherwise = ludo_lower_label(l);
    const ir_label done = ludo_lower_label(l);
    ir_temp result = 0;
    ludo_lower_jump(l, rescues ? IR_JUMP_IF : IR_JUMP_UNLESS, read_tag(l, at), otherwise);
    if (of.scalar != IR_NONE) {
        result = ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = of.scalar, .at = held});
    } else {
        ludo_lower_copy(l, inner, to, held, id);
    }
    ludo_lower_jump(l, IR_JUMP, 0, done);
    ludo_lower_place_label(l, otherwise);
    if (!rescues || !leaves(l, tail, ludo_lower_shape(l, type)->error, held)) {
        const ir_temp value = ludo_lower_as(l, tail, inner, to);
        if (of.scalar != IR_NONE) {
            (void)ludo_lower_emit(
                l, (ir_instruction){.op = IR_COPY, .type = of.scalar, .to = result, .a = value});
        }
    }
    ludo_lower_place_label(l, done);
    return result;
}

void ludo_lower_condition(lowering *l, ludo_node_id id, ir_label otherwise) {
    if (ludo_lower_kind(l, id) != LUDO_AST_BIND_CONDITION) {
        ludo_lower_jump(l, IR_JUMP_UNLESS, ludo_lower_scalar(l, id), otherwise);
        return;
    }
    const ludo_node_id value = ludo_lower_first(l, id);
    const ludo_type_id type = ludo_lower_type_of(l, value);
    const ludo_type_id inner = ludo_lower_shape(l, type)->inner;
    const ir_address at = ludo_lower_place(l, value);
    ludo_lower_jump(l, IR_JUMP_UNLESS, read_tag(l, at), otherwise);
    ludo_lower_copy(l, inner, ludo_lower_bind(l, id, inner), held_in(l, type, at, id), id);
}

/* ---- `?.` (ch2 9.8) --------------------------------------------------------------------- */

/* Any link after the first `?.` has an optional receiver too, though it is written with a dot. */
bool ludo_lower_is_chained(const lowering *l, ludo_node_id id) {
    const ludo_ast_kind kind = ludo_lower_kind(l, id);
    const ludo_ref_kind ref = l->facts[id].ref;
    return (kind == LUDO_AST_MEMBER || kind == LUDO_AST_OPTIONAL_MEMBER) &&
           (ref == LUDO_REF_FIELD || ref == LUDO_REF_COMPONENT || ref == LUDO_REF_LEN) &&
           ludo_lower_shape(l, l->facts[ludo_lower_first(l, id)].type)->kind == LUDO_TYPE_OPTIONAL;
}

/* The link is there exactly when its receiver is. */
void ludo_lower_chain(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id receiver = ludo_lower_first(l, id);
    const ludo_type_id from = ludo_lower_type_of(l, receiver);
    const ludo_type_id inner = ludo_lower_shape(l, from)->inner;
    const ludo_type_id type = ludo_lower_type_of(l, id);
    const ir_address at = ludo_lower_place(l, receiver);
    const ir_address held = held_in(l, from, at, receiver);
    const ir_address link = held_in(l, type, to, id);
    const ir_label done = ludo_lower_label(l);
    const ir_temp is_there = read_tag(l, at);
    write_tag(l, to, is_there);
    ludo_lower_jump(l, IR_JUMP_UNLESS, is_there, done);
    if (l->facts[id].ref == LUDO_REF_LEN) {
        const ir_temp count = ludo_lower_items(l, inner, held, id).count;
        (void)ludo_lower_emit(
            l, (ir_instruction){.op = IR_STORE, .type = IR_U64, .at = link, .a = count});
    } else {
        ludo_lower_copy(l, ludo_lower_shape(l, type)->inner, link,
                        ludo_lower_member(l, id, inner, held), id);
    }
    ludo_lower_place_label(l, done);
}
