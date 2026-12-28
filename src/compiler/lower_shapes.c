/* How a `persist`'s type is made (ir_shape), and what the fields that an item of a List may gain
   are filled with, for a reload that rebuilds a value (ch5 5.7). */
#include "lower.h"

static bool more(lowering *l, const void *made) {
    l->no_memory = l->no_memory || made == NULL;
    return made != NULL;
}

/* What the declaration at `parent` lists, in order: a struct's fields, or what a variant holds. */
static const ir_part *parts_of(lowering *l, ludo_type_id type, ludo_node_id parent, bool variant,
                               ludo_node_id node) {
    const ir_part *first = NULL;
    const ir_part **link = &first;
    for (ludo_node_id it = ludo_lower_first(l, parent); it != 0; it = ludo_lower_next(l, it)) {
        ir_part *made = ludo_arena_alloc(l->arena, sizeof *made);
        if (!more(l, made)) {
            break;
        }
        *made = (ir_part){.node = it,
                          .offset = variant ? ludo_lower_payload_offset(l, type, parent, it)
                                            : ludo_lower_field_offset(l, type, it),
                          .has_default =
                              !variant && ludo_lower_next(l, ludo_lower_first(l, it)) != 0,
                          .shape = ludo_lower_persist_shape(l, l->facts[it].type, node)};
        *link = made;
        link = &made->next;
    }
    return first;
}

static const ir_part *variants_of(lowering *l, ludo_type_id type, ludo_node_id body,
                                  ludo_node_id node) {
    const ir_part *first = NULL;
    const ir_part **link = &first;
    for (ludo_node_id it = ludo_lower_first(l, body); it != 0; it = ludo_lower_next(l, it)) {
        ir_part *made = ludo_arena_alloc(l->arena, sizeof *made);
        if (!more(l, made)) {
            break;
        }
        *made = (ir_part){.node = it, .parts = parts_of(l, type, it, true, node)};
        *link = made;
        link = &made->next;
    }
    return first;
}

/* A type leads back to itself only through a List, so a shape is among the known ones before its
   parts are looked into. */
const ir_shape *ludo_lower_persist_shape(lowering *l, ludo_type_id type, ludo_node_id node) {
    for (const ir_shape *it = l->shapes; it != NULL; it = it->next) {
        if (it->type == type) {
            return it;
        }
    }
    const ludo_type *t = ludo_lower_base(l, type);
    const ludo_type_id base = (ludo_type_id)(t - l->program->types);
    const ludo_type_kind kind = t->kind;
    const ludo_node_id body = t->decl != 0 ? l->nodes[t->decl].last_child : 0;
    const layout of = ludo_lower_layout(l, type, node);
    ir_shape *made = ludo_arena_alloc(l->arena, sizeof *made);
    if (!more(l, made)) {
        return NULL;
    }
    *made = (ir_shape){.type = type, .size = of.size, .align = of.align, .next = l->shapes};
    l->shapes = made;
    if (kind == LUDO_TYPE_STRUCT) {
        made->kind = IR_SHAPE_STRUCT;
        made->parts = parts_of(l, base, body, false, node);
    } else if (kind == LUDO_TYPE_ENUM) {
        made->kind = IR_SHAPE_ENUM;
        made->tag_size = ludo_ir_size(ludo_lower_tag(l, base));
        made->parts = variants_of(l, base, body, node);
    } else if (kind == LUDO_TYPE_OPTIONAL) {
        made->kind = IR_SHAPE_OPTIONAL;
        made->tag_size = ludo_ir_size(IR_BOOL);
        made->inner_at = ludo_lower_held_offset(l, base, node);
        made->inner = ludo_lower_persist_shape(l, ludo_lower_element(l, base), node);
    } else if (kind == LUDO_TYPE_LIST) {
        made->kind = IR_SHAPE_LIST;
        made->inner = ludo_lower_persist_shape(l, ludo_lower_element(l, base), node);
    }
    return made;
}

/* ---- Defaults --------------------------------------------------------------------------- */

/* Each struct that a value may have to be made of without an initialiser's to go by: those in a
   List and in a `?T`. */
typedef struct unfilled {
    const ir_shape *shape;
    struct unfilled *next;
} unfilled;

typedef struct search {
    lowering *l;
    unfilled *seen; /* in there, of any kind, so that a List of its own type ends */
    bool found;
} search;

static bool is_seen(const search *s, const ir_shape *shape) {
    const unfilled *it = s->seen;
    while (it != NULL && it->shape != shape) {
        it = it->next;
    }
    return it != NULL;
}

static bool has_defaults(const ir_shape *shape) {
    const ir_part *it = shape->kind == IR_SHAPE_STRUCT ? shape->parts : NULL;
    while (it != NULL && !it->has_default) {
        it = it->next;
    }
    return it != NULL;
}

/* What a variant holds is kept as it is or not at all, so nothing in there is filled in. */
static void find_unfilled(search *s, const ir_shape *shape, bool inside) {
    if (shape == NULL || (inside && is_seen(s, shape))) {
        return;
    }
    if (inside) {
        unfilled *made = ludo_arena_alloc(s->l->arena, sizeof *made);
        if (!more(s->l, made)) {
            return;
        }
        *made = (unfilled){.shape = shape, .next = s->seen};
        s->seen = made;
        s->found = s->found || has_defaults(shape);
    }
    if (shape->kind == IR_SHAPE_STRUCT) {
        for (const ir_part *it = shape->parts; it != NULL; it = it->next) {
            find_unfilled(s, it->shape, inside);
        }
    }
    find_unfilled(s, shape->inner, true);
}

static void fill_in(lowering *l, const ir_shape *shape) {
    const ir_address at =
        ludo_lower_slot(l, (layout){.size = shape->size, .align = shape->align});
    for (const ir_part *it = shape->parts; it != NULL; it = it->next) {
        if (it->has_default) {
            ludo_lower_into(l, ludo_lower_next(l, ludo_lower_first(l, it->node)),
                            l->facts[it->node].type, ludo_ir_offset(at, it->offset));
        }
    }
    ir_temp args[2];
    args[0] = ludo_lower_const(l, IR_U32, shape->type);
    args[1] = ludo_lower_address_of(l, at);
    (void)ludo_lower_support(l, SUPPORT_PERSIST_DEFAULTS, IR_NONE, args, 2);
}

void ludo_lower_persist_defaults(lowering *l, const ir_shape *shape, ir_temp which) {
    search s = {.l = l};
    find_unfilled(&s, shape, false);
    if (!s.found) {
        return;
    }
    const ir_label same = ludo_lower_label(l);
    const ir_temp changed = ludo_lower_support(l, SUPPORT_PERSIST_CHANGED, IR_BOOL, &which, 1);
    ludo_lower_jump(l, IR_JUMP_UNLESS, changed, same);
    for (const unfilled *it = s.seen; it != NULL; it = it->next) {
        if (has_defaults(it->shape)) {
            fill_in(l, it->shape);
        }
    }
    ludo_lower_place_label(l, same);
}
