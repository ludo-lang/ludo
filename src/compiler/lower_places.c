/* Where an expression's value is: bindings, fields, items; and the views that lend items (ch3 6).
 */
#include "lower.h"

/* The index of `xs[i]`, or the range of `xs[a..<b]`. */
static ludo_node_id bracketed(const lowering *l, ludo_node_id id) {
    return ludo_lower_first(l, ludo_lower_next(l, ludo_lower_first(l, id)));
}

static bool is_index(const lowering *l, ludo_node_id id) {
    if (ludo_lower_kind(l, id) != LUDO_AST_BRACKET) {
        return false;
    }
    const ludo_type_kind by = ludo_lower_shape(l, l->facts[bracketed(l, id)].type)->kind;
    return by != LUDO_TYPE_RANGE && by != LUDO_TYPE_REV_RANGE;
}

/* ---- Items (ch3 6.11) ------------------------------------------------------------------- */

lowered_items ludo_lower_items(lowering *l, ludo_type_id type, ir_address at, ludo_node_id node) {
    const ludo_type *t = ludo_lower_base(l, type);
    if (t->kind == LUDO_TYPE_ARRAY) {
        return (lowered_items){.first = at, .count = ludo_lower_const(l, IR_U64, t->length)};
    }
    if (t->kind != LUDO_TYPE_VIEW && t->kind != LUDO_TYPE_STRING && t->kind != LUDO_TYPE_LIST) {
        (void)ludo_lower_refuse_node(l, node);
        return (lowered_items){0};
    }
    return ludo_lower_view_items(l, at);
}

lowered_items ludo_lower_view_items(lowering *l, ir_address at) {
    const ir_address count = ludo_ir_offset(at, (uint32_t)offsetof(support_view, count));
    lowered_items made = {.first = {.base = IR_AT_TEMP}};
    made.first.which =
        ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = IR_ADDRESS, .at = at});
    made.count = ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = IR_U64, .at = count});
    return made;
}

ir_address ludo_lower_item(lowering *l, lowered_items of, uint32_t size, ir_temp index) {
    const ir_temp at = ludo_lower_emit(
        l, (ir_instruction){.op = IR_ELEMENT, .at = of.first, .b = index, .bits = size});
    return (ir_address){.base = IR_AT_TEMP, .which = at};
}

static ir_temp at_most(lowering *l, ir_comparison comparison, ir_temp a, ir_temp b) {
    return ludo_lower_emit(
        l, (ir_instruction){
               .op = IR_COMPARE, .type = IR_U64, .comparison = comparison, .a = a, .b = b});
}

/* The base, then the index, then the check. */
static ir_address indexed_place(lowering *l, ludo_node_id id) {
    const ludo_node_id receiver = ludo_lower_first(l, id);
    const ludo_type_id type = ludo_lower_type_of(l, receiver);
    const ir_address at = ludo_lower_place(l, receiver);
    const ir_temp index = ludo_lower_scalar(l, bracketed(l, id));
    const lowered_items items = ludo_lower_items(l, type, at, id);
    if (l->refused != NULL) {
        return (ir_address){0};
    }
    const ir_fault outside = {.kind = LUDO_FAULT_OUT_OF_BOUNDS,
                              .node = id,
                              .value_count = 2,
                              .names = {"index", "length"}};
    const ir_temp values[] = {index, items.count};
    ludo_lower_jump(l, IR_JUMP_UNLESS, at_most(l, IR_LESS, index, items.count),
                    ludo_lower_fault(l, &outside, values));
    return ludo_lower_item(l, items, ludo_lower_layout(l, ludo_lower_element(l, type), id).size,
                           index);
}

/* ---- Views ------------------------------------------------------------------------------ */

void ludo_lower_store_view(lowering *l, ir_address to, lowered_items of) {
    const ir_address count_at = ludo_ir_offset(to, (uint32_t)offsetof(support_view, count));
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_STORE,
                                              .type = IR_ADDRESS,
                                              .at = to,
                                              .a = ludo_lower_address_of(l, of.first)});
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_STORE, .type = IR_U64, .at = count_at, .a = of.count});
}

/* A string is a view of its bytes already (ch2 17.2), and an array or a List is lent where it is.
 */
void ludo_lower_view(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_type_id type = ludo_lower_type_of(l, id);
    const ludo_type_kind kind = ludo_lower_base(l, type)->kind;
    if (kind != LUDO_TYPE_ARRAY && kind != LUDO_TYPE_LIST) {
        (void)ludo_lower_expr(l, id, to);
        return;
    }
    ludo_lower_store_view(l, to, ludo_lower_items(l, type, ludo_lower_place(l, id), id));
}

/* xs[a..<b], which shares the items of xs. Both checks are of one fault. */
ir_temp ludo_lower_slice(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id receiver = ludo_lower_first(l, id);
    const ludo_node_id range = bracketed(l, id);
    const ludo_type_id type = ludo_lower_type_of(l, receiver);
    const ir_address at = ludo_lower_place(l, receiver);
    const ir_address bounds = ludo_lower_place(l, range);
    const ludo_type_id bound = ludo_lower_shape(l, ludo_lower_type_of(l, range))->inner;
    const ir_type of = ludo_lower_layout(l, bound, range).scalar;
    const ir_temp from =
        ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = of, .at = bounds});
    const ir_temp until = ludo_lower_emit(
        l, (ir_instruction){
               .op = IR_LOAD, .type = of, .at = ludo_ir_offset(bounds, ludo_ir_size(of))});
    const lowered_items items = ludo_lower_items(l, type, at, id);
    if (l->refused != NULL) {
        return 0;
    }
    const ir_fault outside = {.kind = LUDO_FAULT_OUT_OF_BOUNDS,
                              .node = id,
                              .value_count = 3,
                              .names = {"from", "to", "length"}};
    const ir_temp values[] = {from, until, items.count};
    const ir_label fault = ludo_lower_fault(l, &outside, values);
    ludo_lower_jump(l, IR_JUMP_UNLESS, at_most(l, IR_LESS_EQUAL, from, until), fault);
    ludo_lower_jump(l, IR_JUMP_UNLESS, at_most(l, IR_LESS_EQUAL, until, items.count), fault);
    const uint32_t size = ludo_lower_layout(l, ludo_lower_element(l, type), id).size;
    const ir_temp count = ludo_lower_emit(
        l, (ir_instruction){.op = IR_SUBTRACT, .type = IR_U64, .a = until, .b = from});
    ludo_lower_store_view(
        l, to, (lowered_items){.first = ludo_lower_item(l, items, size, from), .count = count});
    return 0;
}

/* The receiver is evaluated for an array too, though its length is known: it may fault. */
ir_temp ludo_lower_count(lowering *l, ludo_type_id type, ir_address at, ludo_node_id node) {
    if (ludo_lower_base(l, type)->kind == LUDO_TYPE_TEXTBUF) {
        return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD,
                                                   .type = IR_U64,
                                                   .at = ludo_lower_text_length(l, type, at)});
    }
    return ludo_lower_items(l, type, at, node).count;
}

ir_temp ludo_lower_len(lowering *l, ludo_node_id id) {
    const ludo_node_id receiver = ludo_lower_first(l, id);
    const ir_address at = ludo_lower_place(l, receiver);
    return ludo_lower_count(l, ludo_lower_type_of(l, receiver), at, id);
}

/* ---- Places ----------------------------------------------------------------------------- */

/* Whether an expression names memory. The rest have to be evaluated first. */
bool ludo_lower_names_a_place(const lowering *l, ludo_node_id id) {
    const ludo_node_fact *fact = &l->facts[id];
    if (ludo_lower_is_chained(l, id)) {
        return false;
    }
    return fact->ref == LUDO_REF_LOCAL || fact->ref == LUDO_REF_COMPONENT ||
           (fact->ref == LUDO_REF_FIELD && ludo_lower_kind(l, id) == LUDO_AST_MEMBER) ||
           is_index(l, id) ||
           (fact->ref == LUDO_REF_DECL && ludo_lower_kind(l, fact->target) != LUDO_AST_FN);
}

ir_address ludo_lower_member(lowering *l, ludo_node_id id, ludo_type_id type, ir_address at) {
    const ludo_node_fact *fact = &l->facts[id];
    const ludo_type *base = ludo_lower_base(l, type);
    if (fact->ref == LUDO_REF_COMPONENT) { /* of two, and both take four bytes */
        return ludo_ir_offset(at, fact->index * 4);
    }
    return ludo_ir_offset(
        at, base->kind == LUDO_TYPE_FACADE
                ? ludo_lower_facade_offset(l, base->facade, (ludo_facade_field)fact->index, id)
                : ludo_lower_field_offset(l, type, fact->target));
}

ir_address ludo_lower_place(lowering *l, ludo_node_id id) {
    const ludo_node_fact *fact = &l->facts[id];
    const ludo_ast_kind kind = ludo_lower_kind(l, id);
    if (kind == LUDO_AST_MARK || kind == LUDO_AST_GROUP) {
        return ludo_lower_place(l, ludo_lower_first(l, id));
    }
    if (!ludo_lower_names_a_place(l, id)) {
        const ludo_type_id type = ludo_lower_type_of(l, id);
        const ir_address made = ludo_lower_slot(l, ludo_lower_layout(l, type, id));
        ludo_lower_into(l, id, type, made);
        return made;
    }
    if (kind == LUDO_AST_BRACKET) {
        return indexed_place(l, id);
    }
    if (fact->ref == LUDO_REF_COMPONENT || fact->ref == LUDO_REF_FIELD) {
        const ludo_node_id receiver = ludo_lower_first(l, id);
        const ludo_type_id type = ludo_lower_type_of(l, receiver);
        return ludo_lower_member(l, id, type, ludo_lower_place(l, receiver));
    }
    if (ludo_lower_kind(l, fact->target) == LUDO_AST_CONST) {
        return ludo_lower_constant(l, fact->target);
    }
    if (l->places[fact->target].base == IR_AT_NOTHING) {
        (void)ludo_lower_refuse_node(l, id);
    }
    return l->places[fact->target];
}

/* A value of the type, from one place to another. */
void ludo_lower_copy(lowering *l, ludo_type_id type, ir_address to, ir_address from,
                     ludo_node_id node) {
    const layout of = ludo_lower_layout(l, type, node);
    if (of.scalar != IR_NONE) {
        const ir_temp value =
            ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = of.scalar, .at = from});
        (void)ludo_lower_emit(
            l, (ir_instruction){.op = IR_STORE, .type = of.scalar, .at = to, .a = value});
        return;
    }
    if (of.size != 0) { /* the success of a call that yields nothing */
        (void)ludo_lower_emit(
            l, (ir_instruction){.op = IR_COPY_BYTES, .at = to, .from = from, .bits = of.size});
    }
}

/* What a place holds, copied out of it. */
ir_temp ludo_lower_read(lowering *l, ludo_node_id id, layout of, ir_address to) {
    const ir_address at = ludo_lower_place(l, id);
    if (of.scalar != IR_NONE) {
        return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = of.scalar, .at = at});
    }
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_COPY_BYTES, .at = to, .from = at, .bits = of.size});
    return 0;
}
