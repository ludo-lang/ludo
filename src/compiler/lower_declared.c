/* How the types that are made of others lie in memory: structs, enums, arrays, the group that
   several return values make, `?T`, `T rescue E` and TextBuf. All by C's rules (ch3 8.2), and a sum
   type is its tag and then its payload (ch3 8.5). */
#include "constant.h"
#include "lower.h"

/* The most that one value may take. An offset has 31 bits in an instruction, and a frame or an
   area holds more than one value. */
enum { VALUE_MAX = 1 << 30 };

static uint64_t rounded(uint64_t size, uint32_t align) {
    return (size + align - 1) / align * align;
}

/* A layout that is being put together. */
typedef struct making {
    uint64_t size;
    uint32_t align;
} making;

/* Where the next member goes. */
static uint32_t add_member(making *of, layout member) {
    const uint64_t at = rounded(of->size, member.align);
    of->size = at + member.size;
    of->align = member.align > of->align ? member.align : of->align;
    return at <= VALUE_MAX ? (uint32_t)at : 0;
}

static layout finished(lowering *l, making of, ludo_type_id type, ludo_node_id node) {
    const uint64_t size = rounded(of.size, of.align);
    if (size > VALUE_MAX || of.align > VALUE_MAX) {
        char name[96];
        const size_t length = ludo_type_name(l->program, type, name, sizeof name);
        (void)ludo_lower_refuse_named(l, node, "a value as large as a ", name,
                                      length < sizeof name ? length : sizeof name - 1);
        return (layout){.align = 1};
    }
    return (layout){.size = (uint32_t)size, .align = of.align};
}

static ludo_node_id first_part(const lowering *l, ludo_type_id type) {
    const ludo_node_id decl = ludo_lower_base(l, type)->decl;
    return ludo_lower_first(l, l->nodes[decl].last_child);
}

/* ch3 8.3: only up, which the checker saw to. */
static making raised(lowering *l, making of, ludo_type_id type) {
    const ludo_node_id decl = ludo_lower_base(l, type)->decl;
    uint64_t align = 0;
    if (!ludo_declared_align(l->program, decl, &align)) {
        (void)ludo_lower_refuse(l, decl, "this `#align`");
    }
    if (align > of.align) {
        of.align = align > VALUE_MAX ? UINT32_MAX : (uint32_t)align;
    }
    return of;
}

/* ---- Structs and groups ----------------------------------------------------------------- */

/* The fields before `until`, or all of them. */
static making fields(lowering *l, ludo_type_id type, ludo_node_id until, ludo_node_id node,
                     uint32_t *offset) {
    making made = {.align = 1};
    for (ludo_node_id it = first_part(l, type); it != 0; it = ludo_lower_next(l, it)) {
        *offset = add_member(&made, ludo_lower_layout(l, l->facts[it].type, node));
        if (it == until) {
            break;
        }
    }
    return made;
}

uint32_t ludo_lower_field_offset(lowering *l, ludo_type_id type, ludo_node_id field) {
    uint32_t offset = 0;
    (void)fields(l, type, field, field, &offset);
    return offset;
}

const ir_field *ludo_lower_fields(lowering *l, ludo_type_id type, ludo_node_id node) {
    const ir_field *first = NULL;
    const ir_field **link = &first;
    if (ludo_lower_base(l, type)->kind != LUDO_TYPE_STRUCT) {
        return NULL;
    }
    for (ludo_node_id it = first_part(l, type); it != 0; it = ludo_lower_next(l, it)) {
        ir_field *made = ludo_arena_alloc(l->arena, sizeof *made);
        if (made == NULL) {
            l->no_memory = true;
            break;
        }
        *made = (ir_field){.node = it,
                           .offset = ludo_lower_field_offset(l, type, it),
                           .size = ludo_lower_layout(l, l->facts[it].type, node).size,
                           .fields = ludo_lower_fields(l, l->facts[it].type, node)};
        *link = made;
        link = &made->next;
    }
    return first;
}

/* The members before `count`, and where the last of them is. */
static making members(lowering *l, const ludo_type *group, size_t count, ludo_node_id node,
                      uint32_t *offset) {
    making made = {.align = 1};
    for (size_t i = 0; i < count; i++) {
        const ludo_type_id type = ludo_lower_concrete(l, group->params[i]);
        *offset = add_member(&made, ludo_lower_layout(l, type, node));
    }
    return made;
}

uint32_t ludo_lower_member_offset(lowering *l, ludo_type_id group, size_t index,
                                  ludo_node_id node) {
    uint32_t offset = 0;
    (void)members(l, ludo_lower_shape(l, group), index + 1, node, &offset);
    return offset;
}

/* ---- Enums (ch3 8.5) -------------------------------------------------------------------- */

ir_type ludo_lower_tag(const lowering *l, ludo_type_id type) {
    size_t count = 0;
    for (ludo_node_id it = first_part(l, type); it != 0; it = ludo_lower_next(l, it)) {
        count++;
    }
    return count <= 1u << 8 ? IR_U8 : count <= 1u << 16 ? IR_U16 : IR_U32;
}

/* What a variant holds, laid out as a struct, up to `until` or all of it. */
static making payload(lowering *l, ludo_node_id variant, ludo_node_id until, ludo_node_id node,
                      uint32_t *offset) {
    making made = {.align = 1};
    for (ludo_node_id it = ludo_lower_first(l, variant); it != 0; it = ludo_lower_next(l, it)) {
        *offset = add_member(&made, ludo_lower_layout(l, l->facts[it].type, node));
        if (it == until) {
            break;
        }
    }
    return made;
}

/* The widest of the payloads, each from its own start. C has it as a struct of the tag and a
   union, so every payload begins at one place. */
static making payloads(lowering *l, ludo_type_id type, ludo_node_id node) {
    making made = {.align = 1};
    uint32_t ignored = 0;
    for (ludo_node_id it = first_part(l, type); it != 0; it = ludo_lower_next(l, it)) {
        const making one = payload(l, it, 0, node, &ignored);
        made.size = one.size > made.size ? one.size : made.size;
        made.align = one.align > made.align ? one.align : made.align;
    }
    made.size = rounded(made.size, made.align);
    return made;
}

uint32_t ludo_lower_payload_offset(lowering *l, ludo_type_id type, ludo_node_id variant,
                                   ludo_node_id part) {
    const uint32_t tag = ludo_ir_size(ludo_lower_tag(l, type));
    uint32_t offset = 0;
    (void)payload(l, variant, part, part, &offset);
    return (uint32_t)rounded(tag, payloads(l, type, part).align) + offset;
}

/* One that holds nothing is a scalar, its tag, whatever room an `#align` gives it. */
static layout enum_layout(lowering *l, ludo_type_id type, ludo_node_id node) {
    const ir_type tag = ludo_lower_tag(l, type);
    const making held = payloads(l, type, node);
    making made = {.size = ludo_ir_size(tag), .align = ludo_ir_size(tag)};
    if (held.size != 0) {
        (void)add_member(&made, (layout){.align = held.align});
        made.size += held.size;
    }
    layout of = finished(l, raised(l, made, type), type, node);
    of.scalar = held.size == 0 ? tag : IR_NONE;
    return of;
}

/* ---- `?T` and `T rescue E` (ch3 8.5.2) -------------------------------------------------- */

/* The tag has two values, and either payload begins at one offset, as an enum's do. */
static making held(lowering *l, ludo_type_id type, ludo_node_id node, uint32_t *offset) {
    const ludo_type *t = ludo_lower_shape(l, type);
    const bool may_fail = t->kind == LUDO_TYPE_FALLIBLE;
    const layout value = ludo_lower_layout(l, ludo_lower_concrete(l, t->inner), node);
    const layout error = may_fail ? ludo_lower_layout(l, t->error, node) : (layout){.align = 1};
    const layout widest = {.size = value.size > error.size ? value.size : error.size,
                           .align = value.align > error.align ? value.align : error.align};
    making made = {.size = ludo_ir_size(IR_BOOL), .align = 1};
    *offset = add_member(&made, widest);
    return made;
}

uint32_t ludo_lower_held_offset(lowering *l, ludo_type_id type, ludo_node_id node) {
    uint32_t offset = 0;
    (void)held(l, type, node, &offset);
    return offset;
}

/* ---- Arrays ----------------------------------------------------------------------------- */

ludo_type_id ludo_lower_element(lowering *l, ludo_type_id type) {
    return ludo_lower_concrete(l, ludo_lower_base(l, type)->inner);
}

static layout array_layout(lowering *l, ludo_type_id type, ludo_node_id node) {
    const layout element = ludo_lower_layout(l, ludo_lower_element(l, type), node);
    const uint64_t length = ludo_lower_base(l, type)->length;
    const making made = {.size = element.size == 0 || length <= VALUE_MAX ? element.size * length
                                                                          : UINT32_MAX,
                         .align = element.align};
    return finished(l, made, type, node);
}

/* ch2 17.6: a struct of `bytes: [N]u8` and `len: usize`. */
static making text_buffer(lowering *l, ludo_type_id type, ludo_node_id node, uint32_t *offset) {
    making made = {.align = 1};
    (void)add_member(&made, ludo_lower_layout(l, ludo_lower_base(l, type)->inner, node));
    *offset = add_member(&made, (layout){.size = ludo_ir_size(IR_U64), .align = 8});
    return made;
}

uint32_t ludo_lower_text_offset(lowering *l, ludo_type_id type) {
    uint32_t offset = 0;
    (void)text_buffer(l, type, l->node, &offset);
    return offset;
}

layout ludo_lower_made_layout(lowering *l, ludo_type_id type, ludo_node_id node) {
    const ludo_type *t = ludo_lower_base(l, type);
    const ludo_type_id base = (ludo_type_id)(t - l->program->types);
    if (t->kind == LUDO_TYPE_ARRAY) {
        return array_layout(l, base, node);
    }
    uint32_t ignored = 0;
    if (t->kind == LUDO_TYPE_TEXTBUF) {
        return finished(l, text_buffer(l, base, node, &ignored), base, node);
    }
    if (t->kind == LUDO_TYPE_GROUP) {
        return finished(l, members(l, t, t->param_count, node, &ignored), base, node);
    }
    if (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE) {
        return finished(l, held(l, base, node, &ignored), base, node);
    }
    layout *known = &l->layouts[base]; /* a declared type names no generic parameter */
    if (known->align == 0) {
        *known = t->kind == LUDO_TYPE_ENUM
                     ? enum_layout(l, base, node)
                     : finished(l, raised(l, fields(l, base, 0, node, &ignored), base), base, node);
    }
    return *known;
}
