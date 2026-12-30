/* Constants: what folds and to what (ch4 12), settling a constant or a type
   when it is first read, and the declarations that depend on themselves. */
#include "checker.h"

#include <math.h>

/* How far a constant may reach through those below it before the rest is
   pending: each step is native stack. */
#define MAX_DEMANDS 128

/* ch4 12.2.4: the one constant of the standard library that folds. The others
   are the host's handles. */
static bool names_canvas_size(const checker *c, ludo_node_id id) {
    return ludo_check_facade_value(c, id) == LUDO_VALUE_CANVAS_SIZE;
}

/* An element or a field of a constant, at any depth, or a byte of a string as it is written. */
static bool reads_const(checker *c, ludo_node_id id) {
    while (!ludo_check_names_const(c, id) && !names_canvas_size(c, id)) {
        ludo_ast_kind kind = kind_of(c, id);
        if (kind == LUDO_AST_LITERAL) {
            return token_kind(c, id) == LUDO_TOK_STRING;
        }
        if (kind != LUDO_AST_BRACKET && kind != LUDO_AST_MEMBER && kind != LUDO_AST_GROUP) {
            return false;
        }
        id = first(c, id);
    }
    return true;
}

/* The receiver of such a read is of this kind, or its own error says why not. */
static bool receives(const checker *c, ludo_node_id receiver, ludo_type_kind kind) {
    ludo_type_id type = c->facts[receiver].type;
    return type == 0 || soft(c, type) || tkind(c, type) == kind;
}

/* ch4 12.2.3: a variant, of the program's own enums or of a facade's. One that
   is unknown or that carries a payload is reported as itself. */
static bool names_variant(checker *c, ludo_node_id id) {
    ludo_node_id receiver = first(c, id);
    return child_of_kind(c, ludo_check_type_receiver(c, receiver), LUDO_AST_ENUM) != 0 ||
           ludo_check_facade_enum(c, receiver) != 0;
}

/* ch4 12.2's floor, checked structurally: literals, constants, the canvas's
   size, variants, `none`, arithmetic, comparison, bitwise operators, casts, and
   reads of an element, a field or a length, and nothing else. An array or struct literal is
   unfolded's: it is no operand, and no length or alignment. */
bool ludo_check_foldable(checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_MEMBER && (names_canvas_size(c, id) || names_variant(c, id))) {
        return true;
    }
    if (kind == LUDO_AST_MEMBER) {
        /* ch4 13.3: another module's constant. A use or a name that was
           reported is not reported again as no constant. */
        ludo_node_id receiver = first(c, id);
        const ludo_binding *bound = ludo_check_module_receiver(c, receiver);
        ludo_node_id decl = bound != NULL ? ludo_check_lookup_in(c, bound->module, id) : 0;
        return bound != NULL ? decl == 0 || kind_of(c, decl) == LUDO_AST_CONST
                             : reads_const(c, id) && ludo_check_foldable(c, receiver) &&
                                   (receives(c, receiver, LUDO_TYPE_STRUCT) ||
                                    receives(c, receiver, LUDO_TYPE_ARRAY) ||
                                    receives(c, receiver, LUDO_TYPE_STRING) ||
                                    receives(c, receiver, LUDO_TYPE_VEC2));
    }
    if (kind == LUDO_AST_BRACKET) {
        ludo_node_id receiver = first(c, id);
        ludo_node_id index = first(c, next(c, receiver));
        return reads_const(c, id) && ludo_check_foldable(c, receiver) &&
               (receives(c, receiver, LUDO_TYPE_ARRAY) ||
                receives(c, receiver, LUDO_TYPE_STRING)) &&
               index != 0 && next(c, index) == 0 && !ludo_check_is_range(c, index) &&
               ludo_check_foldable(c, index);
    }
    if (kind == LUDO_AST_LITERAL || kind == LUDO_AST_ERROR) {
        return true;
    }
    if (kind == LUDO_AST_IDENT) {
        const ludo_binding *bound = ludo_check_module_receiver(c, id);
        return (ludo_check_lookup_local(c, id) == NULL &&
                kind_of(c, ludo_check_lookup_decl(c, id)) == LUDO_AST_CONST) ||
               (bound != NULL && bound->module == 0) || ludo_check_names_none(c, id);
    }
    if (kind == LUDO_AST_CAST) {
        return ludo_check_foldable(c, first(c, id));
    }
    if (kind != LUDO_AST_GROUP && kind != LUDO_AST_UNARY && kind != LUDO_AST_BINARY) {
        return false;
    }
    if (kind == LUDO_AST_BINARY && token_kind(c, id) == LUDO_TOK_KW_OR &&
        tkind(c, c->facts[first(c, id)].type) == LUDO_TYPE_OPTIONAL) {
        return false; /* it picks between two values, which no operator of 12.2 does */
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (!ludo_check_foldable(c, it)) {
            return false;
        }
    }
    return true;
}

/* ch4 12.2.1: the default a struct literal takes for a field it leaves out, or 0. */
ludo_node_id ludo_check_default_taken(const checker *c, ludo_node_id literal, ludo_node_id field) {
    for (ludo_node_id it = first(c, literal); it != 0; it = next(c, it)) {
        if (kind_of(c, it) == LUDO_AST_NAMED_ITEM && same_name(c, it, field)) {
            return 0;
        }
    }
    return next(c, first(c, field));
}

/* The first field of the struct a literal builds, or 0 where it builds none. */
ludo_node_id ludo_check_fields_built(const checker *c, ludo_node_id literal) {
    const ludo_type *t = type_at(c, c->facts[literal].type);
    return t->kind == LUDO_TYPE_STRUCT ? first(c, child_of_kind(c, t->decl, LUDO_AST_STRUCT)) : 0;
}

static ludo_node_id unfolded(checker *c, ludo_node_id id, ludo_node_id *field);

/* ch1 5.3: a field default is an expression typed by the field. */
void ludo_check_default(checker *c, ludo_node_id field, ludo_node_id value) {
    ludo_type_id type = c->facts[field].type;
    ludo_type_id got = ludo_check_expr(c, value, type);
    if (!ludo_check_assignable(c, got, type)) {
        ludo_check_report(c, value, "bootstrap:check-mismatch",
                          "the default does not have the field's type", field);
    }
}

/* A default folds once, however many constants take it, and so is reported
   once. One that is met again before it is KNOWN does not fold, or is inside
   itself, which a zero-length array allows. One that could fold is checked
   here, before the bodies: it calls nothing, so it needs no signature. */
static bool default_folds(checker *c, ludo_node_id owner, ludo_node_id field, ludo_node_id value) {
    ludo_node_id inner = 0;
    if (c->demands[field] != UNKNOWN) {
        return c->demands[field] == KNOWN;
    }
    c->demands[field] = WORKING;
    if (unfolded(c, value, &inner) != 0) {
        return false;
    }
    ludo_node_id decl = c->decl;
    bool waiting = c->pending;
    c->decl = owner;
    c->pending = false;
    ludo_check_default(c, field, value);
    if (c->pending) {
        c->facts[owner].state = LUDO_CHECK_PENDING;
    }
    c->decl = decl;
    c->pending = c->pending || waiting;
    if (unfolded(c, value, &inner) != 0) {
        return false;
    }
    (void)ludo_check_fold_constant(c, value, field);
    c->demands[field] = KNOWN;
    return true;
}

/* What keeps a const initialiser from folding (ch4 12.2, 12.2.1), or 0: an
   item, or a literal that takes a default which does not fold, with its
   field. Before the initialiser is checked its literals have no types, so then
   this is about its shape alone. */
static ludo_node_id unfolded(checker *c, ludo_node_id id, ludo_node_id *field) {
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_GROUP || kind == LUDO_AST_CAST) {
        return unfolded(c, first(c, id), field);
    }
    if (kind != LUDO_AST_AGGREGATE) {
        return ludo_check_foldable(c, id) ? 0 : id;
    }
    ludo_node_id item = first(c, id);
    if ((at(c, id)->flags & LUDO_AST_PREFIXED) != 0) {
        item = next(c, item);
    }
    for (; item != 0; item = next(c, item)) {
        ludo_node_id value = kind_of(c, item) == LUDO_AST_NAMED_ITEM   ? first(c, item)
                             : kind_of(c, item) == LUDO_AST_KEYED_ITEM ? next(c, first(c, item))
                                                                       : item;
        ludo_node_id found = unfolded(c, value, field);
        if (found != 0) {
            return found;
        }
    }
    for (ludo_node_id it = ludo_check_fields_built(c, id); it != 0; it = next(c, it)) {
        ludo_node_id value = ludo_check_default_taken(c, id, it);
        if (value != 0 && !default_folds(c, type_at(c, c->facts[id].type)->decl, it, value)) {
            *field = it;
            return id;
        }
    }
    return 0;
}

/* What a number of this type is made of: a distinct one is its base's bits. */
static ludo_type_id number_of(const checker *c, ludo_type_id type) {
    return tkind(c, type) == LUDO_TYPE_DISTINCT ? type_at(c, type)->inner : type;
}

/* ch2 2.9.8: a cast that loses information fails the build. It is lossy when
   casting back does not return the value, but between floats it rounds, as any
   float arithmetic does. */
static folded fold_cast(checker *c, ludo_node_id id, ludo_node_id decl) {
    static const folded unknown = {0};
    ludo_type_id from = number_of(c, c->facts[first(c, id)].type);
    ludo_type_id to = number_of(c, c->facts[id].type);
    folded value = ludo_check_fold_constant(c, first(c, id), decl);
    if (!value.known || !is_numeric(c, from) || !is_numeric(c, to)) {
        return (folded){.literal = value.literal};
    }
    folded cast = {.known = true};
    if (ludo_number_cast(tkind(c, from), tkind(c, to), value.bits, value.number, &cast.bits,
                         &cast.number) ||
        (!is_integer(c, from) && !is_integer(c, to))) {
        return cast;
    }
    ludo_check_report(c, id, "bootstrap:check-constant-cast",
                      "this cast loses information in a constant", decl);
    return unknown;
}

/* The bytes a string literal stands for. NULL when there is no memory. */
const uint8_t *ludo_check_string_bytes(checker *c, ludo_node_id literal, size_t *count) {
    size_t length = 0;
    const char *text = text_of(c, literal, &length);
    uint8_t *bytes = ludo_arena_alloc(c->arena, length + 1);
    c->exhausted = c->exhausted || bytes == NULL;
    *count = bytes != NULL ? ludo_literal_string(text, length, bytes) : 0;
    return bytes;
}

/* ch4 12.2.2: what the constant's own literal wrote there, folded when it was. */
static folded fold_read(checker *c, ludo_node_id id, ludo_node_id decl) {
    static const folded unknown = {0};
    ludo_node_id receiver = first(c, id);
    folded from = ludo_check_fold_constant(c, receiver, decl);
    if (c->facts[id].ref == LUDO_REF_COMPONENT) {
        return (folded){.known = from.known,
                        .number = c->facts[id].index == 0 ? from.number : from.y};
    }
    ludo_node_id literal = from.literal;
    const ludo_type *t = type_at(c, c->facts[literal].type);
    ludo_node_id item = first(c, literal);
    const uint8_t *text = NULL;
    size_t length = (size_t)t->length;
    if (t->kind == LUDO_TYPE_STRING) {
        text = ludo_check_string_bytes(c, literal, &length);
    }
    if (kind_of(c, id) == LUDO_AST_MEMBER) {
        ludo_node_id field = c->facts[id].target;
        if (c->facts[id].ref == LUDO_REF_LEN && literal != 0) {
            return (folded){.known = true, .bits = length};
        }
        if (c->facts[id].ref != LUDO_REF_FIELD || t->kind != LUDO_TYPE_STRUCT) {
            return unknown;
        }
        while (item != 0 && !(kind_of(c, item) == LUDO_AST_NAMED_ITEM && same_name(c, item, id))) {
            item = next(c, item);
        }
        return c->constants[item != 0 ? item : next(c, first(c, field))];
    }
    folded index = ludo_check_fold_constant(c, first(c, next(c, receiver)), decl);
    if (!index.known || (t->kind != LUDO_TYPE_ARRAY && text == NULL)) {
        return unknown;
    }
    if (index.bits >= length) {
        ludo_check_report(c, id, "bootstrap:check-constant-bounds",
                          "this index is past the end of a constant array or string", decl);
        return unknown;
    }
    if (text != NULL) {
        return (folded){.known = true, .bits = text[index.bits]};
    }
    for (uint64_t i = 0; i < index.bits && item != 0 && kind_of(c, item) != LUDO_AST_KEYED_ITEM;
         i++) {
        item = next(c, item);
    }
    return c->constants[item];
}

/* ch2 16.1: `-v`, `v + w`, `v - w` and `v * k`, each component as an f32 of its own. */
static folded fold_vec2(checker *c, ludo_node_id id, ludo_node_id decl) {
    ludo_token_kind op = token_kind(c, id);
    folded left = ludo_check_fold_constant(c, first(c, id), decl);
    if (kind_of(c, id) == LUDO_AST_UNARY) {
        return (folded){.known = left.known, .number = -left.number, .y = -left.y};
    }
    folded right = ludo_check_fold_constant(c, next(c, first(c, id)), decl);
    double by = op == LUDO_TOK_STAR ? right.number : right.y;
    return (folded){.known = left.known && right.known,
                    .number = ludo_float_op(LUDO_TYPE_F32, op, left.number, right.number),
                    .y = ludo_float_op(LUDO_TYPE_F32, op, left.y, by)};
}

/* ch4 12.9: an ill-defined operation fails the build. Folds the numbers and
   reports what does not fold; an operand's failure is found even where the
   result is not a number (`1 / 0 == n`). */
static folded fold_kind(checker *c, ludo_node_id id, ludo_node_id decl) {
    static const folded unknown = {0};
    ludo_ast_kind kind = kind_of(c, id);
    ludo_type_id made_of = number_of(c, c->facts[id].type);
    ludo_type_kind type = tkind(c, made_of);
    bool whole = is_integer(c, made_of);
    bool typed = is_numeric(c, made_of);
    folded value = {.known = typed};
    if (kind == LUDO_AST_GROUP) {
        return ludo_check_fold_constant(c, first(c, id), decl);
    }
    if (kind == LUDO_AST_CAST) {
        return fold_cast(c, id, decl);
    }
    if (kind == LUDO_AST_LITERAL && typed && !whole) {
        uint64_t bits = 0;
        size_t length = 0;
        const char *text = text_of(c, id, &length);
        value.number = token_kind(c, id) == LUDO_TOK_FLOAT
                           ? ludo_literal_float(text, length, type == LUDO_TYPE_F32)
                       : ludo_check_literal_value(c, id, &bits) ? (double)bits
                                                                : HUGE_VAL;
        value.number = type == LUDO_TYPE_F32 ? (double)(float)value.number : value.number;
        return value;
    }
    if (kind == LUDO_AST_LITERAL && type == LUDO_TYPE_STRING) {
        return (folded){.literal = id};
    }
    if (kind == LUDO_AST_LITERAL) {
        return typed && ludo_check_literal_value(c, id, &value.bits) ? value : unknown;
    }
    if (c->facts[id].ref == LUDO_REF_FACADE_VALUE) {
        return (folded){.known = c->facts[id].index == LUDO_VALUE_CANVAS_SIZE,
                        .number = LUDO_CANVAS_WIDTH,
                        .y = LUDO_CANVAS_HEIGHT};
    }
    if (kind == LUDO_AST_IDENT || kind == LUDO_AST_MEMBER || kind == LUDO_AST_BRACKET) {
        if (c->facts[id].ref == LUDO_REF_DECL) {
            value = c->constants[c->facts[id].target];
        } else {
            value = kind == LUDO_AST_IDENT ? unknown : fold_read(c, id, decl);
        }
        value.known = value.known && (typed || type == LUDO_TYPE_VEC2);
        return value;
    }
    if (kind == LUDO_AST_NAMED_ITEM || kind == LUDO_AST_KEYED_ITEM) {
        return ludo_check_fold_constant(c, at(c, id)->last_child, decl);
    }
    if (kind == LUDO_AST_AGGREGATE) {
        /* What each item holds is kept for a read of it. Its defaults have folded. */
        for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
            (void)ludo_check_fold_constant(c, it, decl);
        }
        return (folded){.literal = id};
    }
    if (kind != LUDO_AST_UNARY && kind != LUDO_AST_BINARY) {
        return unknown;
    }
    if (type == LUDO_TYPE_VEC2) {
        return fold_vec2(c, id, decl);
    }
    ludo_token_kind op = token_kind(c, id);
    folded left = ludo_check_fold_constant(c, first(c, id), decl);
    folded right = left;
    if (kind == LUDO_AST_BINARY) {
        right = ludo_check_fold_constant(c, next(c, first(c, id)), decl);
    } else if (!whole) {
        value.number = -left.number;
        value.known = value.known && left.known;
        return value;
    } else if (op == LUDO_TOK_MINUS && kind_of(c, first(c, id)) == LUDO_AST_LITERAL) {
        value.bits = 0 - left.bits; /* ch1 3.2.1: in range, or it was reported */
        return left.known ? value : unknown;
    } else if (op == LUDO_TOK_MINUS) {
        left.bits = 0;
    } else {
        left.bits = type <= LUDO_TYPE_I64 ? UINT64_MAX : ludo_check_integer_max(type);
    }
    if (!typed || !left.known || !right.known) {
        return unknown;
    }
    if (!whole) {
        value.number = ludo_float_op(type, op, left.number, right.number);
        return value;
    }
    ludo_integer_status status = ludo_integer_op(type, op, left.bits, right.bits, &value.bits);
    if (status == LUDO_INTEGER_DIVISION_BY_ZERO) {
        ludo_check_report(c, id, "bootstrap:check-constant-division",
                          "this constant divides by zero", decl);
    } else if (status == LUDO_INTEGER_OVERFLOW) {
        ludo_check_report(c, id, "bootstrap:check-constant-overflow",
                          "this constant overflows its type", decl);
    }
    return status == LUDO_INTEGER_OK ? value : unknown;
}

folded ludo_check_fold_constant(checker *c, ludo_node_id id, ludo_node_id decl) {
    folded value = fold_kind(c, id, decl);
    c->constants[id] = value;
    return value;
}

/* A constant position: foldable says what names cannot be there, once. */
ludo_type_id ludo_check_constant(checker *c, ludo_node_id id, ludo_type_id expected) {
    bool within = c->constant;
    c->constant = true;
    ludo_type_id type = ludo_check_expr(c, id, expected);
    c->constant = within;
    return type;
}

/* ch4 12.2, 12.9. id is the declaration, init its initialiser, checked, and want
   the type it is annotated with, or 0. */
static void fold_const(checker *c, ludo_node_id id, ludo_node_id init, ludo_type_id want) {
    ludo_node_id field = 0;
    ludo_node_id blame = unfolded(c, init, &field);
    if (field != 0) {
        ludo_check_report(c, blame, "bootstrap:check-not-constant",
                          "this field is left out, and its default is not constant", field);
        ludo_check_also(c, field, "its default is written here");
    } else if (blame != 0) {
        ludo_check_report(c, blame, "bootstrap:check-not-constant",
                          "a const initialiser folds from literals, constants and operators only",
                          id);
    } else if (ludo_check_carries_view(c, want) && has_elements(c, c->facts[init].type)) {
        ludo_check_report(c, init, "bootstrap:check-not-constant",
                          "a view of a constant is not constant: write the array's type",
                          id); /* 12.2.2 */
    } else {
        c->constants[id] = ludo_check_fold_constant(c, init, id);
    }
}

/* ch1 5.6.1: the annotation, or the initialiser's own type. */
static void check_const(checker *c, ludo_node_id id) {
    ludo_node_id init = at(c, id)->last_child;
    ludo_type_id type = first(c, id) != init ? ludo_check_resolve_type(c, first(c, id)) : 0;
    ludo_type_id got = ludo_check_constant(c, init, type);
    if (type != 0 && !ludo_check_assignable(c, got, type)) {
        ludo_check_report(c, init, "bootstrap:check-mismatch",
                          "the initialiser does not have the annotated type", id);
    }
    fold_const(c, id, init, type);
    c->facts[id].type = type != 0 ? type : got;
}

/* Settles a const or a type declaration the first time something reads it.
   WORKING: it is being settled, so what reads it here is what it waits for.
   UNKNOWN: it is out of reach, and its reader is pending. */
progress ludo_check_demand(checker *c, ludo_node_id decl) {
    if (c->demands[decl] != UNKNOWN || !c->demanding || c->demand_depth == MAX_DEMANDS) {
        return c->demands[decl];
    }
    ludo_node_id reader = c->decl;
    ludo_node_id generics = c->generics;
    bool waiting = c->pending;
    c->demands[decl] = WORKING;
    c->demand_depth++;
    c->decl = decl;
    c->generics = 0;
    c->pending = c->facts[decl].state == LUDO_CHECK_PENDING;
    if (kind_of(c, decl) == LUDO_AST_CONST) {
        check_const(c, decl);
    } else {
        ludo_check_type_decl(c, decl, PASS_TYPES);
    }
    c->facts[decl].state = c->pending || c->facts[decl].state == LUDO_CHECK_PENDING
                               ? LUDO_CHECK_PENDING
                               : LUDO_CHECK_CHECKED;
    c->decl = reader;
    c->generics = generics;
    c->pending = waiting;
    c->demand_depth--;
    c->demands[decl] = KNOWN;
    return KNOWN;
}

/* A literal is checked against the fields of every type it may hold by value,
   so those are settled first. 0, or the type that says why they are not. */
ludo_type_id ludo_check_demand_values(checker *c, ludo_type_id type) {
    while (tkind(c, type) == LUDO_TYPE_OPTIONAL || tkind(c, type) == LUDO_TYPE_ARRAY) {
        type = type_at(c, type)->inner;
    }
    ludo_type_kind kind = tkind(c, type);
    ludo_node_id decl = type_at(c, type)->decl;
    if ((kind != LUDO_TYPE_STRUCT && kind != LUDO_TYPE_ENUM) ||
        c->settled[decl].parts_state != UNKNOWN) {
        return 0;
    }
    progress state = ludo_check_demand(c, decl);
    if (state != KNOWN) {
        /* WORKING is a cycle, which ludo_check_cycles reports */
        return state == WORKING
                   ? simple(LUDO_TYPE_INVALID)
                   : ludo_check_pending(c, c->decl, "types that are nested more than 128 deep");
    }
    c->settled[decl].parts_state = WORKING;
    ludo_node_id body = at(c, decl)->last_child;
    ludo_type_id unready = 0;
    for (ludo_node_id part = first(c, body); part != 0 && unready == 0; part = next(c, part)) {
        if (kind == LUDO_TYPE_STRUCT) {
            unready = ludo_check_demand_values(c, c->facts[part].type);
            continue;
        }
        for (ludo_node_id it = first(c, part); it != 0 && unready == 0; it = next(c, it)) {
            unready = ludo_check_demand_values(c, c->facts[it].type);
        }
    }
    c->settled[decl].parts_state = unready == 0 ? KNOWN : UNKNOWN;
    return unready;
}

/* What one declaration cannot exist without. For a type, the types it holds by
   value. For a constant, the constants its annotation, its initialiser and the
   defaults that takes read, and those in the lengths of the types it is built
   from. */
typedef struct dependencies {
    ludo_node_id root;
    ludo_node_id *seen;   /* per declaration, and per field: the root that last reached it */
    ludo_node_id *origin; /* per declaration: the root's part that reached it */
    ludo_node_id *queue;
    size_t count;
} dependencies;

static void depend(dependencies *s, ludo_node_id decl, ludo_node_id origin) {
    if (s->seen[decl] != s->root) {
        s->seen[decl] = s->root;
        s->origin[decl] = origin;
        s->queue[s->count++] = decl;
    }
}

/* An array of no elements holds none by value, but a constant that is one is
   still built from its element's type. */
static void depend_on_type(const checker *c, dependencies *s, ludo_type_id type,
                           ludo_node_id origin) {
    bool constant = kind_of(c, s->root) == LUDO_AST_CONST;
    while (tkind(c, type) == LUDO_TYPE_OPTIONAL || tkind(c, type) == LUDO_TYPE_FALLIBLE ||
           (tkind(c, type) == LUDO_TYPE_ARRAY && (constant || type_at(c, type)->length != 0))) {
        if (tkind(c, type) == LUDO_TYPE_FALLIBLE) {
            depend_on_type(c, s, type_at(c, type)->error, origin);
        }
        type = type_at(c, type)->inner;
    }
    ludo_type_kind kind = tkind(c, type);
    if (kind == LUDO_TYPE_STRUCT || kind == LUDO_TYPE_ENUM ||
        (kind == LUDO_TYPE_DISTINCT && type_at(c, type)->decl != 0)) {
        depend(s, type_at(c, type)->decl, origin);
    } /* a view, a List, a Handle or a fn holds none of its type by value */
}

/* origin is 0 inside the root's own declaration, where each name is its own. */
static void depend_on_constants(const checker *c, dependencies *s, ludo_node_id id,
                                ludo_node_id origin) {
    if (c->facts[id].ref == LUDO_REF_DECL && kind_of(c, c->facts[id].target) == LUDO_AST_CONST) {
        depend(s, c->facts[id].target, origin != 0 ? origin : id);
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        depend_on_constants(c, s, it, origin);
    }
    if (kind_of(c, id) == LUDO_AST_AGGREGATE && (at(c, id)->flags & LUDO_AST_PREFIXED) != 0) {
        depend_on_type(c, s, c->facts[first(c, id)].type, origin != 0 ? origin : id);
    }
    for (ludo_node_id field = kind_of(c, id) == LUDO_AST_AGGREGATE ? ludo_check_fields_built(c, id)
                                                                   : 0;
         field != 0; field = next(c, field)) {
        ludo_node_id value = ludo_check_default_taken(c, id, field);
        if (value != 0 && s->seen[field] != s->root) {
            s->seen[field] = s->root;
            depend_on_constants(c, s, value, origin != 0 ? origin : id);
        }
    }
}

/* A constant waits for its type, and a type for the constants in its lengths. A
   default is no part of that: a constant waits for those it takes. */
static void depend_on_lengths(const checker *c, dependencies *s, ludo_node_id body,
                              ludo_node_id origin) {
    bool fields = kind_of(c, body) == LUDO_AST_STRUCT;
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        depend_on_constants(c, s, fields ? first(c, part) : part, origin);
    }
}

static void depend_on_parts(const checker *c, dependencies *s, ludo_node_id decl) {
    ludo_node_id origin = decl == s->root ? 0 : s->origin[decl];
    ludo_node_id body = at(c, decl)->last_child;
    ludo_ast_kind kind = kind_of(c, body);
    if (kind_of(c, decl) == LUDO_AST_CONST) {
        for (ludo_node_id it = first(c, decl); it != 0; it = next(c, it)) {
            depend_on_constants(c, s, it, origin);
        }
        depend_on_type(c, s, c->facts[decl].type, origin != 0 ? origin : body);
        return;
    }
    if (kind_of(c, s->root) == LUDO_AST_CONST) {
        depend_on_lengths(c, s, body, origin);
    }
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        ludo_node_id by = origin != 0 ? origin : part;
        if (kind == LUDO_AST_ENUM) {
            for (ludo_node_id it = first(c, part); it != 0; it = next(c, it)) {
                depend_on_type(c, s, c->facts[it].type, by);
            }
        } else if (kind == LUDO_AST_STRUCT || kind == LUDO_AST_DISTINCT) {
            depend_on_type(c, s, c->facts[part].type, by);
        }
    }
}

/* ch2 14.1 for types, ch4 12.3.1 for constants. Reported once per declaration
   on the cycle, at the part that closes it, so the errors together name the
   cycle. Breadth-first, so a long chain costs no native stack. */
void ludo_check_cycles(checker *c, ludo_ast_kind of) {
    size_t nodes = c->ast->count;
    dependencies s = {.seen = ludo_arena_alloc(c->arena, nodes * sizeof *s.seen),
                      .origin = ludo_arena_alloc(c->arena, nodes * sizeof *s.origin),
                      .queue = ludo_arena_alloc(c->arena, (c->decl_count + 1) * sizeof *s.queue)};
    if (s.seen == NULL || s.origin == NULL || s.queue == NULL) {
        c->exhausted = true;
        return;
    }
    memset(s.seen, 0, nodes * sizeof *s.seen);
    for (size_t i = 0; i < c->decl_count; i++) {
        s.root = c->decls[i];
        if (kind_of(c, s.root) != of) {
            continue;
        }
        s.count = 0;
        depend_on_parts(c, &s, s.root);
        for (size_t done = 0; done < s.count && s.seen[s.root] != s.root; done++) {
            depend_on_parts(c, &s, s.queue[done]);
        }
        if (s.seen[s.root] != s.root) {
            continue;
        }
        c->decl = s.root;
        if (of == LUDO_AST_CONST) {
            ludo_check_report(c, s.origin[s.root], "bootstrap:check-constant-cycle",
                              "this constant depends on itself", s.root);
        } else {
            ludo_check_report(c, s.origin[s.root], "bootstrap:check-self-inclusion",
                              "this type contains itself by value", s.root);
        }
    }
}
