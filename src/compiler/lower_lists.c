/* `List` (ch3 11): `List.from`, and the methods. A List is a support_list, and lies as a view of
   its items at its start, so what reads one is with the views (lower_places.c). Reading a List out
   of a place moves it (ch3 3.1.1), so its bytes are copied and never its items. */
#include "lower.h"

static ir_address count_of(ir_address list) {
    return ludo_ir_offset(list, (uint32_t)offsetof(support_list, count));
}

static ir_temp load(lowering *l, ir_type type, ir_address at) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = type, .at = at});
}

static void store(lowering *l, ir_type type, ir_address at, ir_temp value) {
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_STORE, .type = type, .at = at, .a = value});
}

static ir_temp on_counts(lowering *l, ir_op op, ir_temp a, ir_temp b) {
    return ludo_lower_emit(l, (ir_instruction){.op = op, .type = IR_U64, .a = a, .b = b});
}

static ir_temp is_less(lowering *l, ir_temp a, ir_temp b) {
    return ludo_lower_emit(
        l,
        (ir_instruction){.op = IR_COMPARE, .type = IR_U64, .comparison = IR_LESS, .a = a, .b = b});
}

/* ---- Calls that may find no memory (ch3 11.6) ------------------------------------------- */

/* What the call yields when it failed, in the `T rescue OutOfMemory` at `to`: the tag, and the one
   error there is (ch3 9.6.3). Goes to done then. */
static void end_if_failed(lowering *l, ludo_node_id id, ir_address to, ir_temp failed,
                          ir_label done) {
    const uint32_t held = ludo_lower_held_offset(l, ludo_lower_type_of(l, id), id);
    store(l, IR_BOOL, to, failed);
    store(l, IR_U8, ludo_ir_offset(to, held), ludo_lower_const(l, IR_U8, 0));
    ludo_lower_jump(l, IR_JUMP_IF, failed, done);
}

/* Room for more items; whether there was no memory. */
static ir_temp grow(lowering *l, ir_address list, ir_temp more, layout item) {
    ir_temp args[4];
    args[0] = ludo_lower_address_of(l, list);
    args[1] = more;
    args[2] = ludo_lower_const(l, IR_U64, item.size);
    args[3] = ludo_lower_const(l, IR_U64, item.align);
    return ludo_lower_support(l, SUPPORT_LIST_GROW, IR_BOOL, args, 4);
}

/* The place, the value, and then the room for it. */
static void push(lowering *l, ludo_node_id id, ir_address list, ludo_type_id element,
                 ir_address to) {
    const ludo_node_id argument = ludo_lower_first_argument(l, id);
    const layout item = ludo_lower_layout(l, element, argument);
    const ir_label done = ludo_lower_label(l);
    const ir_address made = item.scalar == IR_NONE ? ludo_lower_slot(l, item) : (ir_address){0};
    const ir_temp value = ludo_lower_as(l, argument, element, made);
    const ir_temp one = ludo_lower_const(l, IR_U64, 1);
    end_if_failed(l, id, to, grow(l, list, one, item), done);
    const lowered_items items = ludo_lower_view_items(l, list);
    const ir_address at = ludo_lower_item(l, items, item.size, items.count);
    if (item.scalar != IR_NONE) {
        store(l, item.scalar, at, value);
    } else {
        ludo_lower_copy(l, element, at, made, id);
    }
    store(l, IR_U64, count_of(list), on_counts(l, IR_ADD, items.count, one));
    ludo_lower_place_label(l, done);
}

/* ---- Removal (ch3 11.13) ---------------------------------------------------------------- */

/* A bound and no index: one past the end cuts nothing (ch3 11.13.5). */
static void truncate_to(lowering *l, ir_address list, ir_temp count) {
    const ir_label done = ludo_lower_label(l);
    const ir_temp cuts = is_less(l, count, load(l, IR_U64, count_of(list)));
    ludo_lower_jump(l, IR_JUMP_UNLESS, cuts, done);
    store(l, IR_U64, count_of(list), count);
    ludo_lower_place_label(l, done);
}

/* The item goes out, and the last one into its place. */
static ir_temp swap_remove(lowering *l, ludo_node_id id, ir_address list, ludo_type_id element,
                           ir_temp index, ir_address to) {
    const layout item = ludo_lower_layout(l, element, id);
    const lowered_items items = ludo_lower_view_items(l, list);
    const ir_fault outside = {.kind = LUDO_FAULT_OUT_OF_BOUNDS,
                              .node = id,
                              .value_count = 2,
                              .names = {"index", "length"}};
    const ir_temp values[] = {index, items.count};
    ir_temp removed = 0;
    ludo_lower_jump(l, IR_JUMP_UNLESS, is_less(l, index, items.count),
                    ludo_lower_fault(l, &outside, values));
    const ir_temp last = on_counts(l, IR_SUBTRACT, items.count, ludo_lower_const(l, IR_U64, 1));
    const ir_address at = ludo_lower_item(l, items, item.size, index);
    if (item.scalar != IR_NONE) {
        removed = load(l, item.scalar, at);
    } else {
        ludo_lower_copy(l, element, to, at, id);
    }
    ludo_lower_copy(l, element, at, ludo_lower_item(l, items, item.size, last), id);
    store(l, IR_U64, count_of(list), last);
    return removed;
}

ir_temp ludo_lower_list_method(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id callee = ludo_lower_first(l, id);
    const ludo_node_id receiver = ludo_lower_first(l, callee);
    const uint32_t method = l->facts[callee].index;
    const ludo_type_id element = ludo_lower_element(l, ludo_lower_type_of(l, receiver));
    const ir_address list = ludo_lower_place(l, receiver);
    if (method == LUDO_LIST_PUSH) {
        push(l, id, list, element, to);
        return 0;
    }
    const ir_temp number = ludo_lower_scalar(l, ludo_lower_first_argument(l, id));
    if (method == LUDO_LIST_SWAP_REMOVE) {
        return swap_remove(l, id, list, element, number, to);
    }
    if (method == LUDO_LIST_TRUNCATE) {
        truncate_to(l, list, number);
        return 0;
    }
    const ir_label done = ludo_lower_label(l);
    end_if_failed(l, id, to, grow(l, list, number, ludo_lower_layout(l, element, id)), done);
    ludo_lower_place_label(l, done);
    return 0;
}

/* ---- `List.from` ------------------------------------------------------------------------ */

/* The memory first, and then each item into its place in it. In a `persist` initialiser it is the
   List, and to find no memory is a fault of the declaration's (ch3 11.10, ch5 4.6). */
void ludo_lower_list_from(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id allocator = ludo_lower_first_argument(l, id);
    const ludo_node_id literal = ludo_lower_next(l, allocator);
    const ludo_type_id type = ludo_lower_type_of(l, id);
    const bool may_fail = ludo_lower_shape(l, type)->kind == LUDO_TYPE_FALLIBLE;
    const bool is_scratch = l->facts[allocator].ref != LUDO_REF_HEAP;
    const ludo_type_id element = ludo_lower_element(l, ludo_lower_type_of(l, literal));
    const layout item = ludo_lower_layout(l, element, literal);
    const ir_address list = may_fail ? ludo_ir_offset(to, ludo_lower_held_offset(l, type, id)) : to;
    const ir_label done = ludo_lower_label(l);
    uint64_t count = 0;
    for (ludo_node_id it = ludo_lower_first(l, literal); it != 0; it = ludo_lower_next(l, it)) {
        count++;
    }
    if (is_scratch) {
        (void)ludo_lower_place(l, allocator);
    }
    ir_temp args[5];
    args[0] = ludo_lower_address_of(l, list);
    args[1] = ludo_lower_const(l, IR_U64, count);
    args[2] = ludo_lower_const(l, IR_U64, item.size);
    args[3] = ludo_lower_const(l, IR_U64, item.align);
    args[4] = ludo_lower_const(l, IR_BOOL, is_scratch ? 1 : 0);
    const ir_temp failed = ludo_lower_support(l, SUPPORT_LIST_MAKE, IR_BOOL, args, 5);
    if (may_fail) {
        store(l, IR_BOOL, to, failed);
        const ir_label fits = ludo_lower_label(l);
        ludo_lower_jump(l, IR_JUMP_UNLESS, failed, fits);
        store(l, IR_U8, list, ludo_lower_const(l, IR_U8, 0));
        ludo_lower_jump(l, IR_JUMP, 0, done);
        ludo_lower_place_label(l, fits);
    } else {
        const ir_fault none = {.kind = LUDO_FAULT_ALLOCATION, .node = l->persist};
        ludo_lower_jump(l, IR_JUMP_IF, failed, ludo_lower_fault(l, &none, NULL));
    }
    ir_address at = ludo_lower_view_items(l, list).first;
    for (ludo_node_id it = ludo_lower_first(l, literal); it != 0; it = ludo_lower_next(l, it)) {
        ludo_lower_into(l, it, element, at);
        at.offset += item.size;
    }
    ludo_lower_place_label(l, done);
}
