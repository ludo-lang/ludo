/* An enum's variants (ch2 4.6.1), and `match` (ch2 4). */
#include "lower.h"

/* `Shape.point`, and the call `Shape.circle(r)`: what it holds, left to right, and the tag. */
ir_temp ludo_lower_variant(lowering *l, ludo_node_id id, ir_address to) {
    const bool holds = ludo_lower_kind(l, id) == LUDO_AST_CALL;
    const ludo_node_fact *fact = &l->facts[holds ? ludo_lower_first(l, id) : id];
    const ludo_type_id type = ludo_lower_type_of(l, id);
    if (ludo_lower_shape(l, type)->kind == LUDO_TYPE_OPTIONAL) {
        ludo_lower_optional(l, id, to);
        return 0;
    }
    if (ludo_lower_base(l, type)->kind != LUDO_TYPE_ENUM) {
        return ludo_lower_refuse_node(l, id);
    }
    const ir_type tag = ludo_lower_tag(l, type);
    if (holds) {
        ludo_node_id part = ludo_lower_first(l, fact->target);
        for (ludo_node_id it = ludo_lower_first_argument(l, id); it != 0;
             it = ludo_lower_next_argument(l, id, it), part = ludo_lower_next(l, part)) {
            const uint32_t at = ludo_lower_payload_offset(l, type, fact->target, part);
            ludo_lower_into(l, it, l->facts[part].type, ludo_ir_offset(to, at));
        }
    }
    const ir_temp which = ludo_lower_const(l, tag, fact->index);
    if (ludo_lower_layout(l, type, id).scalar != IR_NONE) {
        return which;
    }
    ludo_lower_store(l, tag, to, which);
    return 0;
}

/* ---- `match` ---------------------------------------------------------------------------- */

/* Goes on when the value is of the pattern, whose names then hold copies, and to
   otherwise when it is not. */
static void lower_pattern(lowering *l, ludo_node_id id, typed_place of, ir_label otherwise) {
    const ludo_ast_kind kind = ludo_lower_kind(l, id);
    const ludo_node_fact *fact = &l->facts[id];
    l->node = id;
    if (kind == LUDO_AST_PATTERN_DISCARD) {
        return;
    }
    if (fact->ref == LUDO_REF_BINDS) {
        ludo_lower_copy(l, of.type, ludo_lower_bind(l, id, of.type), of.at, id);
        return;
    }
    const bool optional = ludo_lower_shape(l, of.type)->kind == LUDO_TYPE_OPTIONAL;
    const bool facade = fact->ref == LUDO_REF_FACADE_VARIANT; /* an enum under `$.`: its tag */
    if (!facade && (fact->ref != LUDO_REF_VARIANT ||
                    (!optional && ludo_lower_base(l, of.type)->kind != LUDO_TYPE_ENUM))) {
        (void)ludo_lower_refuse_type(l, id, "a pattern for a value of type ", of.type);
        return;
    }
    const ir_type tag = optional ? IR_BOOL
                        : facade ? ludo_lower_layout(l, of.type, id).scalar
                                 : ludo_lower_tag(l, of.type);
    const ir_temp found = ludo_lower_load(l, tag, of.at);
    const ir_temp wanted = ludo_lower_const(l, tag, fact->index);
    const ir_temp same = ludo_lower_emit(
        l, (ir_instruction){
               .op = IR_COMPARE, .type = tag, .comparison = IR_EQUAL, .a = found, .b = wanted});
    ludo_lower_jump(l, IR_JUMP_UNLESS, same, otherwise);
    if (kind != LUDO_AST_PATTERN_VARIANT) {
        return; /* it holds nothing, and a qualified one's child is its type */
    }
    if (optional) { /* `some(x)`, or `none()`, which holds nothing */
        const ludo_node_id some = ludo_lower_first(l, id);
        const ludo_type_id inner = ludo_lower_shape(l, of.type)->inner;
        const uint32_t offset = ludo_lower_held_offset(l, of.type, id);
        if (some != 0) {
            lower_pattern(l, some, (typed_place){inner, ludo_ir_offset(of.at, offset)}, otherwise);
        }
        return;
    }
    ludo_node_id part = ludo_lower_first(l, fact->target);
    for (ludo_node_id it = ludo_lower_first(l, id); it != 0;
         it = ludo_lower_next(l, it), part = ludo_lower_next(l, part)) {
        const uint32_t offset = ludo_lower_payload_offset(l, of.type, fact->target, part);
        lower_pattern(l, it, (typed_place){l->facts[part].type, ludo_ir_offset(of.at, offset)},
                      otherwise);
    }
}

/* The value is read where it is: an arm's names are copies before its body can write it. The
   checker saw that some arm is taken (ch2 4.3). */
void ludo_lower_match(lowering *l, ludo_node_id id) {
    const ludo_node_id subject = ludo_lower_first(l, id);
    const typed_place value = ludo_lower_typed_place(l, subject);
    const ir_label done = ludo_lower_label(l);
    for (ludo_node_id arm = ludo_lower_next(l, subject); arm != 0; arm = ludo_lower_next(l, arm)) {
        const ludo_node_id pattern = ludo_lower_first(l, arm);
        const ir_label otherwise = ludo_lower_label(l);
        lower_pattern(l, pattern, value, otherwise);
        ludo_lower_block(l, ludo_lower_next(l, pattern));
        ludo_lower_jump(l, IR_JUMP, 0, done);
        ludo_lower_place_label(l, otherwise);
    }
    ludo_lower_place_label(l, done);
}
