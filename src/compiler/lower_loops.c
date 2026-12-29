/* Loops (ch1 6.9 to 6.11, ch3 12). */
#include "lower.h"

/* The body, for one turn. A `break` in it goes to done, and a `continue` to again. */
static void lower_turn(lowering *l, ludo_node_id block, lowered_loop loop) {
    const lowered_loop outer = l->fn->loop;
    l->fn->loop = loop;
    ludo_lower_block(l, block);
    l->fn->loop = outer;
}

void ludo_lower_leave_turn(lowering *l, ludo_node_id id) {
    const bool ends = ludo_lower_kind(l, id) == LUDO_AST_BREAK;
    ludo_lower_jump(l, IR_JUMP, 0, ends ? l->fn->loop.done : l->fn->loop.again);
}

void ludo_lower_while(lowering *l, ludo_node_id id) {
    const ludo_node_id asked = ludo_lower_first(l, id);
    const lowered_loop loop = {.done = ludo_lower_label(l), .again = ludo_lower_label(l)};
    ludo_lower_place_label(l, loop.again);
    ludo_lower_condition(l, asked, loop.done);
    lower_turn(l, ludo_lower_next(l, asked), loop);
    ludo_lower_jump(l, IR_JUMP, 0, loop.again);
    ludo_lower_place_label(l, loop.done);
}

/* ---- `for` ------------------------------------------------------------------------------ */

/* One end of a range, which is evaluated once. Its two are of one type. */
static ir_temp bound(lowering *l, ir_type type, ir_address range, uint32_t which) {
    return ludo_lower_load(l, type, ludo_ir_offset(range, which * ludo_ir_size(type)));
}

static ir_temp stepped(lowering *l, ir_op op, ir_type type, ir_temp from, ir_temp to) {
    const ir_temp one = ludo_lower_const(l, type, 1);
    return ludo_lower_emit(l,
                           (ir_instruction){.op = op, .type = type, .to = to, .a = from, .b = one});
}

static void bind_scalar(lowering *l, ludo_node_id name, ir_type type, ir_temp value) {
    if (ludo_lower_kind(l, name) == LUDO_AST_DISCARD) {
        return;
    }
    const ir_address at = ludo_lower_bind(l, name, ludo_lower_type_of(l, name));
    ludo_lower_store(l, type, at, value);
}

/* ch3 12.3. The bounds are compared as their own type, and a step goes only from one end towards
   the other, so it always fits. */
static void lower_range(lowering *l, ludo_node_id name, ludo_node_id subject, ludo_node_id block) {
    const ludo_type_id type = ludo_lower_type_of(l, subject);
    const ludo_type *range = ludo_lower_shape(l, type);
    const bool descends = range->kind == LUDO_TYPE_REV_RANGE;
    const ir_type of = ludo_lower_layout(l, range->inner, subject).scalar;
    const ir_address at = ludo_lower_place(l, subject);
    const ir_temp first = bound(l, of, at, 0);
    const ir_temp last = bound(l, of, at, 1);
    const lowered_loop loop = {.done = ludo_lower_label(l), .again = ludo_lower_label(l)};
    const ir_label top = ludo_lower_label(l);
    const ir_temp cursor =
        ludo_lower_emit(l, (ir_instruction){.op = IR_COPY, .type = of, .a = first});
    ludo_lower_place_label(l, top);
    const ir_temp goes_on =
        ludo_lower_emit(l, (ir_instruction){.op = IR_COMPARE,
                                            .type = of,
                                            .comparison = descends ? IR_GREATER : IR_LESS,
                                            .a = cursor,
                                            .b = last});
    ludo_lower_jump(l, IR_JUMP_UNLESS, goes_on, loop.done);
    if (descends) { /* the first bound is the one that is left out */
        (void)stepped(l, IR_SUBTRACT, of, cursor, cursor);
    }
    bind_scalar(l, name, of, cursor);
    lower_turn(l, block, loop);
    ludo_lower_place_label(l, loop.again);
    if (!descends) {
        (void)stepped(l, IR_ADD, of, cursor, cursor);
    }
    ludo_lower_jump(l, IR_JUMP, 0, top);
    ludo_lower_place_label(l, loop.done);
}

typedef struct loop_names {
    ludo_node_id index; /* what `xs.pairs()` gives first (ch3 12.4), or 0 */
    ludo_node_id item;
} loop_names;

/* ch3 12.2. The items are found once, and each turn has its own: a copy, or where the subject is
   marked the item itself. */
static void lower_items(lowering *l, ludo_node_id id, loop_names names, ludo_node_id subject,
                        ludo_node_id block) {
    const ludo_node_id name = names.item;
    const typed_place whole = ludo_lower_typed_place(l, subject);
    const lowered_items items = ludo_lower_items(l, whole, id);
    if (l->refused != NULL) {
        return;
    }
    const ludo_type_id element = ludo_lower_element(l, whole.type);
    const uint32_t size = ludo_lower_layout(l, element, subject).size;
    const lowered_loop loop = {.done = ludo_lower_label(l), .again = ludo_lower_label(l)};
    const ir_label top = ludo_lower_label(l);
    const ir_temp zero = ludo_lower_const(l, IR_U64, 0);
    const ir_temp cursor =
        ludo_lower_emit(l, (ir_instruction){.op = IR_COPY, .type = IR_U64, .a = zero});
    ludo_lower_place_label(l, top);
    const ir_temp goes_on = ludo_lower_emit(l, (ir_instruction){.op = IR_COMPARE,
                                                                .type = IR_U64,
                                                                .comparison = IR_LESS,
                                                                .a = cursor,
                                                                .b = items.count});
    ludo_lower_jump(l, IR_JUMP_UNLESS, goes_on, loop.done);
    if (names.index != 0) {
        bind_scalar(l, names.index, IR_U64, cursor);
    }
    const ir_address item = ludo_lower_item(l, items, size, cursor);
    if (l->facts[id].index != 0) {
        l->places[name] = item;
    } else if (ludo_lower_kind(l, name) != LUDO_AST_DISCARD) {
        ludo_lower_copy(l, element, ludo_lower_bind(l, name, element), item, name);
    }
    lower_turn(l, block, loop);
    ludo_lower_place_label(l, loop.again);
    (void)stepped(l, IR_ADD, IR_U64, cursor, cursor);
    ludo_lower_jump(l, IR_JUMP, 0, top);
    ludo_lower_place_label(l, loop.done);
}

/* ch2 17.7: each turn decodes one, and moves the cursor on. */
static void lower_chars(lowering *l, ludo_node_id name, ludo_node_id subject, ludo_node_id block) {
    const ir_address text = ludo_lower_place(l, subject);
    const ir_address cursor = ludo_lower_slot(l, (layout){.size = 8, .align = 8});
    const ir_temp count = ludo_lower_view_items(l, text).count;
    const lowered_loop loop = {.done = ludo_lower_label(l), .again = ludo_lower_label(l)};
    const ir_temp zero = ludo_lower_const(l, IR_U64, 0);
    ludo_lower_store(l, IR_U64, cursor, zero);
    ludo_lower_place_label(l, loop.again);
    const ir_temp from = ludo_lower_load(l, IR_U64, cursor);
    const ir_temp goes_on = ludo_lower_emit(
        l, (ir_instruction){
               .op = IR_COMPARE, .type = IR_U64, .comparison = IR_LESS, .a = from, .b = count});
    ludo_lower_jump(l, IR_JUMP_UNLESS, goes_on, loop.done);
    ir_temp args[2];
    args[0] = ludo_lower_address_of(l, text);
    args[1] = ludo_lower_address_of(l, cursor);
    const ir_temp one = ludo_lower_support(l, SUPPORT_NEXT_CHAR, IR_U32, args, 2);
    bind_scalar(l, name, IR_U32, one);
    lower_turn(l, block, loop);
    ludo_lower_jump(l, IR_JUMP, 0, loop.again);
    ludo_lower_place_label(l, loop.done);
}

void ludo_lower_for(lowering *l, ludo_node_id id) {
    const ludo_node_id bindings = ludo_lower_first(l, id);
    const ludo_node_id subject = ludo_lower_next(l, bindings);
    const ludo_node_id block = ludo_lower_next(l, subject);
    const ludo_node_id name = ludo_lower_first(l, bindings);
    const ludo_type_kind kind = ludo_lower_shape(l, ludo_lower_type_of(l, subject))->kind;
    const ludo_node_id callee = ludo_lower_first(l, subject);
    if (l->facts[callee].ref == LUDO_REF_PAIRS) {
        const loop_names pair = {.index = name, .item = ludo_lower_next(l, name)};
        lower_items(l, id, pair, ludo_lower_first(l, callee), block);
    } else if (kind == LUDO_TYPE_RANGE || kind == LUDO_TYPE_REV_RANGE) {
        lower_range(l, name, subject, block);
    } else if (kind == LUDO_TYPE_CHARS) {
        lower_chars(l, name, subject, block);
    } else {
        lower_items(l, id, (loop_names){.item = name}, subject, block);
    }
}
