/* Text (ch2 17): `format`, `TextBuf` and `chars()`. Bytes are made and cut by the support code. */
#include "lower.h"

static ir_temp count_const(lowering *l, uint64_t count) {
    return ludo_lower_const(l, IR_U64, count);
}

/* An expression that is text of any kind, as a view of its bytes: the view's address. */
static ir_temp text_view(lowering *l, ludo_node_id id) {
    const ir_address view = ludo_lower_slot(l, ludo_lower_view_layout());
    ludo_lower_view(l, id, view);
    return ludo_lower_address_of(l, view);
}

/* ---- `format` (ch2 17.5) ---------------------------------------------------------------- */

/* Part of a format string's own bytes. */
static void add_piece(lowering *l, ir_address text, size_t from, size_t to) {
    if (to > from) {
        ir_temp args[2];
        args[0] = ludo_lower_address_of(l, ludo_ir_offset(text, (uint32_t)from));
        args[1] = count_const(l, to - from);
        (void)ludo_lower_support(l, SUPPORT_TEXT_ADD, IR_NONE, args, 2);
    }
}

/* It is read as soon as it is evaluated: a later one may write what it named. */
static void add_hole(lowering *l, ludo_node_id id) {
    const ludo_type_id type = ludo_lower_type_of(l, id);
    if (ludo_lower_layout(l, type, id).scalar == IR_NONE) {
        const ir_temp view = text_view(l, id);
        (void)ludo_lower_support(l, SUPPORT_TEXT_ADD_TEXT, IR_NONE, &view, 1);
        return;
    }
    ir_temp args[2];
    args[0] = ludo_lower_const(l, IR_U32, (uint64_t)ludo_lower_base(l, type)->kind);
    args[1] = ludo_lower_scalar(l, id);
    (void)ludo_lower_support(l, SUPPORT_TEXT_ADD_VALUE, IR_NONE, args, 2);
}

/* No byte is written before the last hole is read. */
void ludo_lower_format(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id written_to = ludo_lower_next(l, ludo_lower_first(l, id));
    const ludo_node_id literal = ludo_lower_next(l, written_to);
    const typed_place place = ludo_lower_typed_place(l, written_to);
    size_t count = 0;
    const ir_address text = ludo_lower_literal_bytes(l, literal, &count);
    if (l->no_memory) {
        return;
    }
    size_t from = 0;
    ir_temp args[3];
    args[0] = ludo_lower_support(l, SUPPORT_TEXT_BEGIN, IR_U64, NULL, 0);
    for (ludo_node_id it = ludo_lower_next(l, literal); it != 0; it = ludo_lower_next(l, it)) {
        size_t hole = from; /* looked for anew: what a hole says may move the literals */
        (void)ludo_format_hole(l->out->literals + text.offset, count, &hole);
        add_piece(l, text, from, hole);
        add_hole(l, it);
        from = hole + 2;
    }
    add_piece(l, text, from, count);
    const ir_address view = ludo_lower_slot(l, ludo_lower_view_layout());
    ludo_lower_store_view(l, view, ludo_lower_items(l, place, written_to));
    args[1] = ludo_lower_address_of(l, view);
    args[2] = ludo_lower_address_of(l, to);
    (void)ludo_lower_support(l, SUPPORT_TEXT_END, IR_NONE, args, 3);
}

/* ---- TextBuf (ch2 17.6) ----------------------------------------------------------------- */

ir_address ludo_lower_text_length(lowering *l, typed_place of) {
    return ludo_ir_offset(of.at, ludo_lower_text_offset(l, of.type));
}

/* `{}`: no bytes yet, and each of them 0. */
void ludo_lower_empty_text(lowering *l, ludo_node_id id, ir_address to) {
    ir_temp args[2];
    args[0] = ludo_lower_address_of(l, to);
    args[1] = count_const(l, ludo_lower_layout(l, ludo_lower_type_of(l, id), id).size);
    (void)ludo_lower_support(l, SUPPORT_ZERO_BYTES, IR_NONE, args, 2);
}

ir_temp ludo_lower_text_method(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id callee = ludo_lower_first(l, id);
    const typed_place buffer = ludo_lower_typed_place(l, ludo_lower_first(l, callee));
    const ir_address length = ludo_lower_text_length(l, buffer);
    if (l->facts[callee].index == LUDO_TEXT_CLEAR) {
        ludo_lower_store(l, IR_U64, length, count_const(l, 0));
        return 0;
    }
    if (l->facts[callee].index == LUDO_TEXT_VIEW) {
        const ir_temp count = ludo_lower_load(l, IR_U64, length);
        ludo_lower_store_view(l, to, (lowered_items){.first = buffer.at, .count = count});
        return 0;
    }
    ir_temp args[4];
    args[3] = text_view(l, ludo_lower_first_argument(l, id));
    args[0] = ludo_lower_address_of(l, buffer.at);
    args[1] = count_const(l, ludo_lower_base(l, buffer.type)->length);
    args[2] = ludo_lower_address_of(l, length);
    return ludo_lower_support(l, SUPPORT_TEXT_APPEND, IR_NONE, args, 4);
}

/* ---- `chars()` (ch2 17.7) --------------------------------------------------------------- */

/* The text it reads, which nothing writes while it lives (ch3 6.7): a `for` decodes it. */
void ludo_lower_chars(lowering *l, ludo_node_id id, ir_address to) {
    ludo_lower_view(l, ludo_lower_first(l, ludo_lower_first(l, id)), to);
}
