/* Where the Lists are in a value of a type (ir_owned), for what outlives a turn. */
#include "lower.h"

static ir_owned *add(lowering *l, ir_owned of) {
    ir_owned *made = ludo_arena_alloc(l->arena, sizeof *made);
    if (made == NULL) {
        l->no_memory = true;
        return NULL;
    }
    *made = of;
    return made;
}

/* A List's comes before its items' is looked for, and is found again there: a type leads back to
   itself only through a List. */
static const ir_owned *owned_list(lowering *l, ludo_type_id type, ludo_node_id node) {
    for (const owned_list_type *it = l->owned_lists; it != NULL; it = it->next) {
        if (it->type == type) {
            return it->of;
        }
    }
    const ludo_type_id element = ludo_lower_element(l, type);
    ir_owned *made = add(l, (ir_owned){.kind = IR_OWNED_LIST});
    owned_list_type *entry = ludo_arena_alloc(l->arena, sizeof *entry);
    if (made == NULL || entry == NULL) {
        l->no_memory = true;
        return NULL;
    }
    *entry = (owned_list_type){.type = type, .of = made, .next = l->owned_lists};
    l->owned_lists = entry;
    made->item_size = ludo_lower_layout(l, element, node).size;
    made->item = ludo_lower_owned(l, element, node);
    return made;
}

/* The same parts with this one, when it holds any. */
static const ir_owned_part *with_part(lowering *l, const ir_owned_part *parts, ludo_type_id type,
                                      uint32_t offset, uint32_t tag, ludo_node_id node) {
    const ir_owned *of = ludo_lower_owned(l, type, node);
    if (of == NULL) {
        return parts;
    }
    ir_owned_part *made = ludo_arena_alloc(l->arena, sizeof *made);
    if (made == NULL) {
        l->no_memory = true;
        return parts;
    }
    *made = (ir_owned_part){.offset = offset, .tag = tag, .of = of, .next = parts};
    return made;
}

static const ir_owned_part *struct_parts(lowering *l, ludo_type_id type, ludo_node_id body,
                                         ludo_node_id node) {
    const ir_owned_part *parts = NULL;
    for (ludo_node_id it = ludo_lower_first(l, body); it != 0; it = ludo_lower_next(l, it)) {
        parts =
            with_part(l, parts, l->facts[it].type, ludo_lower_field_offset(l, type, it), 0, node);
    }
    return parts;
}

static const ir_owned_part *enum_parts(lowering *l, ludo_type_id type, ludo_node_id body,
                                       ludo_node_id node) {
    const ir_owned_part *parts = NULL;
    uint32_t tag = 0;
    for (ludo_node_id variant = ludo_lower_first(l, body); variant != 0;
         variant = ludo_lower_next(l, variant), tag++) {
        for (ludo_node_id it = ludo_lower_first(l, variant); it != 0; it = ludo_lower_next(l, it)) {
            parts = with_part(l, parts, l->facts[it].type,
                              ludo_lower_payload_offset(l, type, variant, it), tag, node);
        }
    }
    return parts;
}

const ir_owned *ludo_lower_owned(lowering *l, ludo_type_id type, ludo_node_id node) {
    const ludo_type *t = ludo_lower_base(l, type);
    const ludo_type_id base = (ludo_type_id)(t - l->program->types);
    const ludo_type_kind kind = t->kind;
    const ludo_type_id error = t->error;
    const ludo_node_id body = t->decl != 0 ? l->nodes[t->decl].last_child : 0;
    ir_owned made = {.kind = IR_OWNED_PARTS};
    if (kind == LUDO_TYPE_LIST) {
        return owned_list(l, base, node);
    }
    if (kind == LUDO_TYPE_ARRAY) {
        const ludo_type_id element = ludo_lower_element(l, base);
        made = (ir_owned){.kind = IR_OWNED_ARRAY, .count = t->length};
        made.item_size = ludo_lower_layout(l, element, node).size;
        made.item = ludo_lower_owned(l, element, node);
        return made.item != NULL ? add(l, made) : NULL;
    }
    if (kind == LUDO_TYPE_OPTIONAL || kind == LUDO_TYPE_FALLIBLE) {
        const uint32_t at = ludo_lower_held_offset(l, base, node);
        const uint32_t there = kind == LUDO_TYPE_OPTIONAL ? 1 : 0;
        made.tag_size = ludo_ir_size(IR_BOOL);
        made.parts = with_part(l, NULL, ludo_lower_element(l, base), at, there, node);
        made.parts = error != 0 ? with_part(l, made.parts, error, at, 1, node) : made.parts;
    } else if (kind == LUDO_TYPE_STRUCT) {
        made.parts = struct_parts(l, base, body, node);
    } else if (kind == LUDO_TYPE_ENUM) {
        made.tag_size = ludo_ir_size(ludo_lower_tag(l, base));
        made.parts = enum_parts(l, base, body, node);
    }
    return made.parts != NULL ? add(l, made) : NULL;
}
