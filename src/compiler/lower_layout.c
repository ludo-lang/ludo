/* How types lie in memory: ch3 8 for what it covers, and C's rules for the rest. */
#include "lower.h"

#include "frontend/facades.h"

static const layout NOWHERE = {.size = 0, .align = 1, .scalar = IR_NONE};
static const layout TWO_WORDS = {.size = 16, .align = 8, .scalar = IR_NONE};
static const layout TWO_HALVES = {.size = 8, .align = 4, .scalar = IR_NONE};

layout ludo_lower_view_layout(void) { return TWO_WORDS; }

static layout scalar(ir_type type) {
    return (layout){.size = ludo_ir_size(type), .align = ludo_ir_size(type), .scalar = type};
}

ludo_type_id ludo_lower_concrete(const lowering *l, ludo_type_id type) {
    const ludo_type *t = &l->program->types[type];
    if (t->kind == LUDO_TYPE_PARAM && l->fn->type_args != NULL) {
        size_t index = 0;
        for (ludo_node_id it = ludo_lower_first(l, l->fn->generics); it != 0;
             it = ludo_lower_next(l, it), index++) {
            if (it == t->decl) {
                return l->fn->type_args[index];
            }
        }
    }
    return type;
}

ludo_type_id ludo_lower_type_of(const lowering *l, ludo_node_id node) {
    return ludo_lower_concrete(l, l->facts[node].type);
}

const ludo_type *ludo_lower_base(const lowering *l, ludo_type_id type) {
    const ludo_type *t = &l->program->types[type];
    while (t->kind == LUDO_TYPE_DISTINCT) {
        t = &l->program->types[t->inner];
    }
    return t;
}

static layout struct_layout(lowering *l, const facade_type_row *row, ludo_facade_field until,
                            ludo_node_id node);

/* A facade's type. A closed enum is its tag, which every one of them fits in a byte (ch3 8.5). */
static layout facade_layout(lowering *l, ludo_facade_type type, ludo_node_id node) {
    const facade_type_row *row = &ludo_facade_types[type];
    if (row->variants != NULL) {
        return scalar(IR_U8);
    }
    if (type == LUDO_FACADE_PAINT) {
        return TWO_HALVES; /* support_paint */
    }
    if (type == LUDO_FACADE_COLOR || type == LUDO_FACADE_VOICE || type == LUDO_FACADE_SCRATCH) {
        return scalar(IR_U32);
    }
    if (type == LUDO_FACADE_VOICE_PATCH) { /* its fields are optional ones */
        (void)ludo_lower_refuse_named(l, node, "a value of type ", row->name, strlen(row->name));
        return NOWHERE;
    }
    return struct_layout(l, row, LUDO_FIELD_COUNT, node);
}

/* A type as the facades' own tables write it: only what a field of a struct has. */
static layout signature_layout(lowering *l, signature_type of, ludo_node_id node) {
    if (of.kind == LUDO_TYPE_DISTINCT) {
        of = (signature_type){ludo_facade_types[of.of].base, 0};
    }
    return of.kind == LUDO_TYPE_FACADE   ? facade_layout(l, (ludo_facade_type)of.of, node)
           : of.kind == LUDO_TYPE_VEC2   ? TWO_HALVES
           : of.kind == LUDO_TYPE_VIEW   ? TWO_WORDS
           : of.kind == LUDO_TYPE_BOOL   ? scalar(IR_BOOL)
           : of.kind == LUDO_TYPE_EXTERN ? scalar(IR_U32)
                                         : scalar(IR_F32);
}

/* The fields before `until`, and with COUNT the whole struct: C's rules (ch3 8.2). */
static layout struct_layout(lowering *l, const facade_type_row *row, ludo_facade_field until,
                            ludo_node_id node) {
    layout made = NOWHERE;
    for (uint32_t i = 0; i < LUDO_FIELD_COUNT; i++) {
        const bool has = ((row->required | row->defaulted) >> i & 1u) != 0;
        if (!has || i > (uint32_t)until) {
            continue;
        }
        const layout field = signature_layout(l, ludo_facade_fields[i].type, node);
        made.size = (made.size + field.align - 1) / field.align * field.align;
        if (i == (uint32_t)until) {
            return made; /* its size is where the field is */
        }
        made.size += field.size;
        made.align = field.align > made.align ? field.align : made.align;
    }
    made.size = (made.size + made.align - 1) / made.align * made.align;
    return made;
}

uint32_t ludo_lower_facade_offset(lowering *l, ludo_facade_type type, ludo_facade_field field,
                                  ludo_node_id node) {
    return struct_layout(l, &ludo_facade_types[type], field, node).size;
}

static layout refuse_type(lowering *l, ludo_type_id type, ludo_node_id node) {
    char name[96];
    const size_t length = ludo_type_name(l->program, type, name, sizeof name);
    (void)ludo_lower_refuse_named(l, node, "a value of type ", name,
                                  length < sizeof name ? length : sizeof name - 1);
    return NOWHERE;
}

layout ludo_lower_layout(lowering *l, ludo_type_id type, ludo_node_id node) {
    const ludo_type *t = ludo_lower_base(l, type);
    switch (t->kind) {
    case LUDO_TYPE_UNIT:
        return NOWHERE;
    case LUDO_TYPE_BOOL:
        return scalar(IR_BOOL);
    case LUDO_TYPE_I8:
        return scalar(IR_I8);
    case LUDO_TYPE_I16:
        return scalar(IR_I16);
    case LUDO_TYPE_I32:
        return scalar(IR_I32);
    case LUDO_TYPE_I64:
        return scalar(IR_I64);
    case LUDO_TYPE_U8:
        return scalar(IR_U8);
    case LUDO_TYPE_U16:
        return scalar(IR_U16);
    case LUDO_TYPE_U32:
    case LUDO_TYPE_CHAR:
    case LUDO_TYPE_TARGET:
        return scalar(IR_U32);
    case LUDO_TYPE_U64:
    case LUDO_TYPE_USIZE:
        return scalar(IR_U64);
    case LUDO_TYPE_F32:
        return scalar(IR_F32);
    case LUDO_TYPE_F64:
        return scalar(IR_F64);
    case LUDO_TYPE_VEC2:
    case LUDO_TYPE_IVEC2:
        return TWO_HALVES;
    case LUDO_TYPE_STRING:
    case LUDO_TYPE_VIEW:
        return TWO_WORDS; /* support_view */
    case LUDO_TYPE_STRUCT:
    case LUDO_TYPE_ENUM:
    case LUDO_TYPE_ARRAY:
    case LUDO_TYPE_GROUP:
        return ludo_lower_made_layout(l, type, node);
    case LUDO_TYPE_RANGE:
    case LUDO_TYPE_REV_RANGE: { /* its bounds, as they are written */
        const layout bound = ludo_lower_layout(l, t->inner, node);
        return (layout){.size = 2 * bound.size, .align = bound.align, .scalar = IR_NONE};
    }
    case LUDO_TYPE_FACADE:
        return facade_layout(l, t->facade, node);
    case LUDO_TYPE_PENDING:
        (void)ludo_lower_refuse_node(l, node);
        return NOWHERE;
    case LUDO_TYPE_NONE:
    case LUDO_TYPE_INVALID:
    case LUDO_TYPE_DISTINCT:
    case LUDO_TYPE_PARAM:
    case LUDO_TYPE_LIST:
    case LUDO_TYPE_HANDLE:
    case LUDO_TYPE_OPTIONAL:
    case LUDO_TYPE_FN:
    case LUDO_TYPE_FALLIBLE:
    case LUDO_TYPE_INTERFACE:
    case LUDO_TYPE_TEXTBUF:
    case LUDO_TYPE_CHARS:
    case LUDO_TYPE_EXTERN:
    case LUDO_TYPE_MODULE:
        break;
    }
    return refuse_type(l, type, node);
}
