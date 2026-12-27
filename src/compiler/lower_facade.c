/* What is under `$.` (ch6): its calls, its constants and its struct literals. The host is
   reached through the support code. */
#include "lower.h"

#include "frontend/facades.h"

/* Evaluated into memory, and its address. */
static ir_temp in_memory(lowering *l, ludo_node_id it) {
    const ir_address at = ludo_lower_slot(l, ludo_lower_layout(l, ludo_lower_type_of(l, it), it));
    (void)ludo_lower_expr(l, it, at);
    return ludo_lower_address_of(l, at);
}

/* A Color is its four channels, r lowest: written as bytes, and read as one u32. */
static ir_temp rgb8(lowering *l, const ir_temp *channels) {
    const ir_address at = ludo_lower_slot(l, (layout){.size = 4, .align = 4});
    const ir_temp opaque = ludo_lower_const(l, IR_U8, 255);
    for (uint32_t i = 0; i < 4; i++) {
        (void)ludo_lower_emit(l, (ir_instruction){.op = IR_STORE,
                                                  .type = IR_U8,
                                                  .at = ludo_ir_offset(at, i),
                                                  .a = i < 3 ? channels[i] : opaque});
    }
    return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = IR_U32, .at = at});
}

ir_temp ludo_lower_facade_call(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id callee = ludo_lower_first(l, id);
    const uint32_t which = l->facts[callee].index;
    const ludo_node_id first = ludo_lower_first_argument(l, id);
    (void)to;
    if (which == LUDO_FACADE_PRINT) {
        const ir_address view = ludo_lower_slot(l, ludo_lower_view_layout());
        ludo_lower_view(l, first, view);
        const ir_temp text = ludo_lower_address_of(l, view);
        return ludo_lower_support(l, SUPPORT_PRINT, IR_NONE, &text, 1);
    }
    if (which == LUDO_FACADE_SET_CANVAS) {
        ludo_lower_effect(l, first); /* the window opened with it (ch5 9.4) */
        return 0;
    }
    if (which == LUDO_FACADE_RGB8) {
        ir_temp channels[3];
        ludo_node_id it = first;
        for (size_t i = 0; i < 3; i++, it = ludo_lower_next_argument(l, id, it)) {
            channels[i] = ludo_lower_scalar(l, it);
        }
        return rgb8(l, channels);
    }
    if (which == LUDO_FACADE_FILL_RECT) {
        const ir_temp target = ludo_lower_scalar(l, first);
        const ir_temp args[] = {target, in_memory(l, ludo_lower_next_argument(l, id, first))};
        return ludo_lower_support(l, SUPPORT_FILL_RECT, IR_NONE, args, 2);
    }
    return ludo_lower_refuse_node(l, id);
}

/* ch5 9.2, ch6 4.8.6, 4.9.10. */
ir_temp ludo_lower_facade_value(lowering *l, ludo_node_id id, ir_address to) {
    if (l->facts[id].index != LUDO_VALUE_CANVAS_SIZE) {
        return ludo_lower_refuse_node(l, id);
    }
    const ir_temp where = ludo_lower_address_of(l, to);
    return ludo_lower_support(l, SUPPORT_CANVAS_SIZE, IR_NONE, &where, 1);
}

/* What a literal left out (ch6 4.5.8). */
static void fill_defaults(lowering *l, ludo_node_id id, ludo_facade_type type, uint32_t written,
                          ir_address to) {
    const uint32_t missing = ludo_facade_types[type].defaulted & ~written;
    if ((missing & ~(1u << LUDO_FIELD_BLEND)) != 0) {
        const char *name = ludo_facade_types[type].name;
        (void)ludo_lower_refuse_named(l, id, "a literal of ", name, strlen(name));
        return;
    }
    if (missing != 0) {
        const uint32_t at = ludo_lower_facade_offset(l, type, LUDO_FIELD_BLEND, id);
        const ir_temp alpha = ludo_lower_const(l, IR_U8, LUDO_BLEND_ALPHA);
        (void)ludo_lower_emit(
            l, (ir_instruction){
                   .op = IR_STORE, .type = IR_U8, .at = ludo_ir_offset(to, at), .a = alpha});
    }
}

/* Its items are evaluated as they are written, and then the defaults. */
ir_temp ludo_lower_facade_struct(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_facade_type type = ludo_lower_base(l, ludo_lower_type_of(l, id))->facade;
    ludo_node_id item = ludo_lower_first(l, id);
    uint32_t written = 0;
    if ((l->nodes[id].flags & LUDO_AST_PREFIXED) != 0) {
        item = ludo_lower_next(l, item);
    }
    for (; item != 0; item = ludo_lower_next(l, item)) {
        const ludo_facade_field field = (ludo_facade_field)l->facts[item].index;
        const uint32_t at = ludo_lower_facade_offset(l, type, field, item);
        ludo_lower_into(l, ludo_lower_first(l, item), ludo_lower_type_of(l, item),
                        ludo_ir_offset(to, at));
        written |= 1u << (uint32_t)field;
    }
    fill_defaults(l, id, type, written, to);
    return 0;
}
