/* `{...}` where a struct or an array is meant (ch3 5). Its items are evaluated as they are
   written, each into its place. */
#include "lower.h"

static bool is_written(const lowering *l, ludo_node_id item, ludo_node_id field) {
    while (item != 0 && l->facts[item].target != field) {
        item = ludo_lower_next(l, item);
    }
    return item != 0;
}

/* The named items, and then in the order of the fields the defaults of the others (ch1 5.3). */
static void make_struct(lowering *l, ludo_type_id type, ludo_node_id items, ir_address to) {
    const ludo_node_id decl = ludo_lower_base(l, type)->decl;
    for (ludo_node_id it = items; it != 0; it = ludo_lower_next(l, it)) {
        const ludo_node_id field = l->facts[it].target;
        ludo_lower_into(l, ludo_lower_first(l, it), l->facts[field].type,
                        ludo_ir_offset(to, ludo_lower_field_offset(l, type, field)));
    }
    for (ludo_node_id it = ludo_lower_first(l, l->nodes[decl].last_child); it != 0;
         it = ludo_lower_next(l, it)) {
        const ludo_node_id fallback = ludo_lower_next(l, ludo_lower_first(l, it));
        if (fallback != 0 && !is_written(l, items, it)) {
            ludo_lower_into(l, fallback, l->facts[it].type,
                            ludo_ir_offset(to, ludo_lower_field_offset(l, type, it)));
        }
    }
}

/* The value at `value` in every item from `index` on. */
static void fill(lowering *l, ludo_type_id element, uint64_t index, uint64_t length, ir_address to,
                 ir_address value, ludo_node_id node) {
    const lowered_items items = {.first = to, .count = ludo_lower_const(l, IR_U64, length)};
    const ir_label top = ludo_lower_label(l);
    const ir_temp first = ludo_lower_const(l, IR_U64, index);
    const ir_temp one = ludo_lower_const(l, IR_U64, 1);
    const ir_temp cursor =
        ludo_lower_emit(l, (ir_instruction){.op = IR_COPY, .type = IR_U64, .a = first});
    const uint32_t size = ludo_lower_layout(l, element, node).size;
    ludo_lower_place_label(l, top);
    ludo_lower_copy(l, element, ludo_lower_item(l, items, size, cursor), value, node);
    (void)ludo_lower_emit(
        l, (ir_instruction){.op = IR_ADD, .type = IR_U64, .to = cursor, .a = cursor, .b = one});
    const ir_temp goes_on = ludo_lower_emit(l, (ir_instruction){.op = IR_COMPARE,
                                                                .type = IR_U64,
                                                                .comparison = IR_LESS,
                                                                .a = cursor,
                                                                .b = items.count});
    ludo_lower_jump(l, IR_JUMP_IF, goes_on, top);
}

/* The items, and then the fill, which is evaluated once whatever it fills (ch3 5.10.1). */
static void make_array(lowering *l, ludo_type_id type, ludo_node_id items, ir_address to) {
    const ludo_type_id element = ludo_lower_element(l, type);
    const uint64_t length = ludo_lower_base(l, type)->length;
    uint64_t index = 0;
    for (ludo_node_id it = items; it != 0; it = ludo_lower_next(l, it), index++) {
        const layout of = ludo_lower_layout(l, element, it);
        if (ludo_lower_kind(l, it) == LUDO_AST_KEYED_ITEM) {
            const ir_address value = ludo_lower_slot(l, of);
            ludo_lower_into(l, ludo_lower_next(l, ludo_lower_first(l, it)), element, value);
            if (index < length) {
                fill(l, element, index, length, to, value, it);
            }
            return; /* it is the last (ch3 5.10.1) */
        }
        ludo_lower_into(l, it, element, ludo_ir_offset(to, (uint32_t)index * of.size));
    }
}

ir_temp ludo_lower_aggregate(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_type_id type = ludo_lower_type_of(l, id);
    const ludo_type_kind kind = ludo_lower_base(l, type)->kind;
    ludo_node_id items = ludo_lower_first(l, id);
    if (kind == LUDO_TYPE_FACADE) {
        return ludo_lower_facade_struct(l, id, to);
    }
    if ((l->nodes[id].flags & LUDO_AST_PREFIXED) != 0) {
        items = ludo_lower_next(l, items);
    }
    if (kind == LUDO_TYPE_STRUCT) {
        make_struct(l, type, items, to);
        return 0;
    }
    if (kind == LUDO_TYPE_TEXTBUF) {
        ludo_lower_empty_text(l, id, to);
        return 0;
    }
    if (kind == LUDO_TYPE_ARRAY) {
        make_array(l, type, items, to);
        return 0;
    }
    return ludo_lower_refuse_node(l, id);
}
