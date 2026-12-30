/* An expression by its kind, and what needs no file of its own: names, members,
   marks, `rescue` and indexing. */
#include "checker.h"

/* A top-level declaration read as a value, wherever it is declared. id is the
   expression that names it. */
ludo_type_id ludo_check_decl_value(checker *c, ludo_node_id id, ludo_node_id decl) {
    c->facts[id].ref = LUDO_REF_DECL;
    c->facts[id].target = decl;
    ludo_ast_kind kind = kind_of(c, decl);
    if (kind == LUDO_AST_FN && child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS) != 0) {
        /* ch2 5.8: a generic becomes a value only when instantiated. */
        ludo_check_report(c, id, "bootstrap:check-generic-value",
                          "a generic function is a value only with its type arguments",
                          first(c, child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS)));
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_AST_TYPE_DECL) {
        ludo_check_report(c, id, "bootstrap:check-not-a-value", "this names a type, not a value",
                          id);
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_AST_PERSIST) {
        /* ch5 4.2.5: where one may be named, it is a local (check_persist). */
        if (!c->constant && c->top_level) {
            ludo_check_report(c, id, "bootstrap:check-persist-scope",
                              "top level runs in order, and this `persist` is declared below", id);
        } else if (!c->constant) {
            ludo_check_report(c, id, "bootstrap:check-persist-scope",
                              "a function names no `persist`: take it as a parameter", id);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_AST_CONST && ludo_check_demand(c, decl) == WORKING) {
        return simple(LUDO_TYPE_INVALID); /* a cycle, which ludo_check_cycles reports */
    }
    if (c->facts[decl].type == 0 || kind == LUDO_AST_EXTERN_FN ||
        (kind == LUDO_AST_CONST && c->facts[decl].state == LUDO_CHECK_PENDING)) {
        return ludo_check_pending_with(c, id, decl); /* extern fn is a later band's */
    }
    return c->facts[decl].type;
}

/* The prelude's `none` (ch2 9.2), where no nearer name hides it. */
bool ludo_check_names_none(checker *c, ludo_node_id id) {
    return kind_of(c, id) == LUDO_AST_IDENT && named(c, id, "none") &&
           ludo_check_lookup_local(c, id) == NULL && ludo_check_lookup_decl(c, id) == 0 &&
           ludo_check_lookup_binding(c, id) == NULL;
}

/* `some(x)`, by the prelude's `some` (ch2 9.2), known before the call is checked. */
bool ludo_check_calls_some(checker *c, ludo_node_id id) {
    ludo_node_id callee = first(c, id);
    return kind_of(c, id) == LUDO_AST_CALL && kind_of(c, callee) == LUDO_AST_IDENT &&
           named(c, callee, "some") && ludo_check_lookup_local(c, callee) == NULL &&
           ludo_check_lookup_decl(c, callee) == 0;
}

static ludo_type_id check_ident(checker *c, ludo_node_id id, ludo_type_id expected) {
    local *entry = ludo_check_lookup_local(c, id);
    if (entry != NULL) {
        c->facts[id].ref = entry->persistent ? LUDO_REF_DECL : LUDO_REF_LOCAL;
        c->facts[id].target = entry->def;
        ludo_check_use_local(c, entry, id);
        return entry->type;
    }
    ludo_node_id decl = ludo_check_lookup_decl(c, id);
    if (decl != 0) {
        return ludo_check_decl_value(c, id, decl);
    }
    const ludo_binding *bound = ludo_check_lookup_binding(c, id);
    if (bound != NULL) {
        if (bound->module != 0) {
            ludo_check_report(c, id, "bootstrap:check-not-a-value",
                              "this names a module, not a value", id);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    if (named(c, id, "none")) {
        /* ch2 9.2: the prelude's nullary constructor for ?T, typed by context. */
        if (expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL) {
            c->facts[id].ref = LUDO_REF_VARIANT;
            c->facts[id].index = 0;
            return expected;
        }
        if (expected != 0 && soft(c, expected)) {
            return expected;
        }
        ludo_check_report(c, id, "bootstrap:check-ambiguous-none",
                          "nothing here fixes which ?T this is", id);
        return simple(LUDO_TYPE_INVALID);
    }
    if (named(c, id, "heap")) {
        if (c->persist != 0) {
            c->facts[id].ref = LUDO_REF_HEAP;
            return ludo_check_pending(
                c, id,
                "`heap` outside `List.from`"); /* passed on: Allocator has no methods here yet */
        }
        ludo_check_report(
            c, id, "bootstrap:check-heap",
            "`heap` is named only in a `persist` initialiser: take an allocator as a parameter",
            id); /* ch3 9.12, ch5 4.5.8 */
        return simple(LUDO_TYPE_INVALID);
    }
    if (ludo_check_in_unread_prelude(c, id)) {
        return ludo_check_pending_named(c, id, "", words_of(c, id));
    }
    if (!ludo_check_report_joined_name(c, id)) {
        ludo_check_report(c, id, "bootstrap:check-unknown-name", "nothing in scope has this name",
                          id);
    }
    return simple(LUDO_TYPE_INVALID);
}

ludo_node_id ludo_check_find_field(const checker *c, ludo_node_id decl, ludo_node_id name,
                                   uint32_t *index) {
    ludo_node_id body = child_of_kind(c, decl, LUDO_AST_STRUCT);
    uint32_t i = 0;
    for (ludo_node_id it = first(c, body); it != 0; it = next(c, it), i++) {
        if (same_name(c, it, name)) {
            *index = i;
            return it;
        }
    }
    return 0;
}

ludo_node_id ludo_check_find_variant(const checker *c, ludo_node_id decl, ludo_node_id name,
                                     uint32_t *index) {
    ludo_node_id body = child_of_kind(c, decl, LUDO_AST_ENUM);
    uint32_t i = 0;
    for (ludo_node_id it = first(c, body); it != 0; it = next(c, it), i++) {
        if (same_name(c, it, name)) {
            *index = i;
            return it;
        }
    }
    return 0;
}

/* The name is one of a Color's channels (ch6 4.3.7.3). */
static bool find_channel(const checker *c, ludo_node_id name, uint32_t *index) {
    static const char *const channels[] = {"r", "g", "b", "a"};
    for (uint32_t i = 0; i < sizeof channels / sizeof channels[0]; i++) {
        if (named(c, name, channels[i])) {
            *index = i;
            return true;
        }
    }
    return false;
}

/* Whether select_member has a value for this name that is not a function. */
bool ludo_check_has_plain_field(checker *c, ludo_node_id name, ludo_type_id receiver) {
    const ludo_type *t = type_at(c, receiver);
    uint32_t index = 0;
    ludo_type_id type = 0;
    if (t->kind == LUDO_TYPE_STRUCT) {
        ludo_node_id field = ludo_check_find_field(c, t->decl, name, &index);
        return field != 0 && !soft(c, c->facts[field].type) &&
               tkind(c, c->facts[field].type) != LUDO_TYPE_FN;
    }
    if (is_facade(c, receiver, LUDO_FACADE_COLOR)) {
        return find_channel(c, name, &index);
    }
    if (t->kind == LUDO_TYPE_FACADE) {
        return ludo_check_find_facade_field(c, t->facade, name, &index, &type);
    }
    if (t->kind == LUDO_TYPE_VEC2 || t->kind == LUDO_TYPE_IVEC2) {
        return named(c, name, "x") || named(c, name, "y");
    }
    return (reads_items(c, receiver) || t->kind == LUDO_TYPE_TEXTBUF) && named(c, name, "len");
}

/* A facade's struct whose fields read as they are declared. Each of a VoicePatch is optional. */
static bool fields_can_be_read(ludo_facade_type type) {
    const ludo_facade_type_row *row = &ludo_facade_types[type];
    return (row->required | row->defaulted) != 0 && type != LUDO_FACADE_VOICE_PATCH;
}

/* A field or component of a value of type receiver, named by the member
   node's token. */
static ludo_type_id select_member(checker *c, ludo_node_id id, ludo_type_id receiver) {
    ludo_type_kind kind = tkind(c, receiver);
    if (soft(c, receiver)) {
        return receiver;
    }
    if (kind == LUDO_TYPE_STRUCT) {
        uint32_t index = 0;
        ludo_node_id field = ludo_check_find_field(c, type_at(c, receiver)->decl, id, &index);
        if (field == 0) {
            /* ch2 1.5: no promotion. A UFCS callee never reaches here. */
            ludo_check_report(c, id, "bootstrap:check-unknown-field",
                              "the type declares no such field", id);
            return simple(LUDO_TYPE_INVALID);
        }
        c->facts[id].ref = LUDO_REF_FIELD;
        c->facts[id].target = field;
        c->facts[id].index = index;
        return c->facts[field].type;
    }
    if (kind == LUDO_TYPE_FACADE && fields_can_be_read(type_at(c, receiver)->facade)) {
        uint32_t index = 0;
        ludo_type_id type = 0;
        if (ludo_check_find_facade_field(c, type_at(c, receiver)->facade, id, &index, &type)) {
            c->facts[id].ref = LUDO_REF_FIELD;
            c->facts[id].index = index;
            return type;
        }
        if (ludo_facade_types[type_at(c, receiver)->facade].open) {
            return ludo_check_pending_named(c, id, "the field ", words_of(c, id));
        }
        ludo_check_report(c, id, "bootstrap:check-unknown-field", "the type declares no such field",
                          id);
        return simple(LUDO_TYPE_INVALID);
    }
    if ((reads_items(c, receiver) || kind == LUDO_TYPE_TEXTBUF) && named(c, id, "len")) {
        c->facts[id].ref = LUDO_REF_LEN; /* ch3 6.10, ch2 17.2.2 */
        return simple(LUDO_TYPE_USIZE);
    }
    if ((kind == LUDO_TYPE_VEC2 || kind == LUDO_TYPE_IVEC2) &&
        (named(c, id, "x") || named(c, id, "y"))) {
        c->facts[id].ref = LUDO_REF_COMPONENT;
        c->facts[id].index = named(c, id, "x") ? 0u : 1u;
        return simple(kind == LUDO_TYPE_VEC2 ? LUDO_TYPE_F32 : LUDO_TYPE_I32);
    }
    uint32_t channel = 0;
    if (is_facade(c, receiver, LUDO_FACADE_COLOR)) {
        if (!find_channel(c, id, &channel)) {
            ludo_check_report(c, id, "bootstrap:check-unknown-field",
                              "the type declares no such field", id);
            return simple(LUDO_TYPE_INVALID);
        }
        c->facts[id].ref = LUDO_REF_CHANNEL;
        c->facts[id].index = channel;
        return simple(LUDO_TYPE_U8);
    }
    if (kind == LUDO_TYPE_OPTIONAL) {
        /* ch2 9.10: ?T is never used where T is required. */
        ludo_check_report(c, id, "bootstrap:check-optional-as-value",
                          "this is ?T: handle the absence with `?.`, `or` or a bind", id);
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_TYPE_PARAM) {
        /* ch2 5.5: an interface provides functions, never a field. */
        ludo_check_report(c, id, "bootstrap:check-unknown-field", "the type declares no such field",
                          id);
        return simple(LUDO_TYPE_INVALID);
    }
    return ludo_check_pending_named(c, id, "the member ",
                                    words_of(c, id)); /* a buffer's bytes, a facade's own members */
}

/* The module binding an expression names, unless a nearer name shadows it. */
const ludo_binding *ludo_check_module_receiver(checker *c, ludo_node_id receiver) {
    return kind_of(c, receiver) == LUDO_AST_IDENT && ludo_check_lookup_local(c, receiver) == NULL &&
                   ludo_check_lookup_decl(c, receiver) == 0
               ? ludo_check_lookup_binding(c, receiver)
               : NULL;
}

/* The receiver is a type name: Shape.point, or Shape.circle as a callee, and
   either through a module: shapes.Shape.point. */
ludo_node_id ludo_check_type_receiver(checker *c, ludo_node_id receiver) {
    ludo_node_id decl = 0;
    if (kind_of(c, receiver) == LUDO_AST_MEMBER) {
        const ludo_binding *bound = ludo_check_module_receiver(c, first(c, receiver));
        decl = bound != NULL ? ludo_check_find_qualified(c, first(c, receiver), receiver) : 0;
        if (kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
            c->facts[first(c, receiver)].ref = LUDO_REF_MODULE;
            c->facts[first(c, receiver)].target = bound->module;
        }
    } else if (kind_of(c, receiver) == LUDO_AST_IDENT &&
               ludo_check_lookup_local(c, receiver) == NULL) {
        decl = ludo_check_lookup_decl(c, receiver);
    }
    return kind_of(c, decl) == LUDO_AST_TYPE_DECL ? decl : 0;
}

/* ch2 4.6.1: a variant is constructed qualified by its type. */
ludo_type_id ludo_check_variant_ref(checker *c, ludo_node_id id, ludo_node_id decl, bool called) {
    ludo_type_id type = c->facts[decl].type;
    if (soft(c, type) || tkind(c, type) != LUDO_TYPE_ENUM) {
        return soft(c, type) ? ludo_check_pending_with(c, id, decl)
                             : ludo_check_pending_path(c, id, "the associated function ", id);
    }
    uint32_t index = 0;
    ludo_node_id variant = ludo_check_find_variant(c, decl, id, &index);
    if (variant == 0) {
        ludo_check_report(c, id, "bootstrap:check-unknown-variant",
                          "the type declares no such variant", id);
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[id].ref = LUDO_REF_VARIANT;
    c->facts[id].target = variant;
    c->facts[id].index = index;
    if (!called && first(c, variant) != 0) {
        ludo_check_report(c, id, "bootstrap:check-arity", "this variant carries a payload", id);
        return simple(LUDO_TYPE_INVALID);
    }
    return type;
}

/* The callee or value `$.a` or `$.a.b...` starts at the root. */
bool ludo_check_rooted(const checker *c, ludo_node_id id) {
    while (kind_of(c, id) == LUDO_AST_MEMBER) {
        id = first(c, id);
    }
    return is_root(c, id);
}

/* The enum `$.graphics.Style` that an expression names, or 0. */
ludo_type_id ludo_check_facade_enum(checker *c, ludo_node_id id) {
    ludo_node_id module = first(c, id);
    if (kind_of(c, id) != LUDO_AST_MEMBER || kind_of(c, module) != LUDO_AST_MEMBER ||
        !is_root(c, first(c, module))) {
        return 0;
    }
    ludo_type_id type = ludo_check_find_facade_type(c, NULL, module, id);
    return type != 0 && ludo_facade_types[type_at(c, type)->facade].variants != NULL ? type : 0;
}

/* The constant `$.graphics.canvas_size` that an expression names, or
   ludo_facade_value_count. */
uint32_t ludo_check_facade_value(const checker *c, ludo_node_id id) {
    ludo_node_id module = first(c, id);
    uint32_t i = 0;
    if (kind_of(c, id) != LUDO_AST_MEMBER || kind_of(c, module) != LUDO_AST_MEMBER ||
        !is_root(c, first(c, module))) {
        return (uint32_t)ludo_facade_value_count;
    }
    while (i < ludo_facade_value_count && !(named(c, module, ludo_facade_values[i].module) &&
                                            named(c, id, ludo_facade_values[i].name))) {
        i++;
    }
    return i;
}

/* `$.graphics.Style.crisp`, `$.graphics.canvas_size` and `.x` of either. */
static ludo_type_id check_facade_value(checker *c, ludo_node_id id) {
    ludo_node_id name = first(c, id);
    ludo_node_id module = first(c, name);
    if (is_root(c, module)) { /* `name` is the module, `id` its member */
        uint32_t value = ludo_check_facade_value(c, id);
        if (value == ludo_facade_value_count) {
            return ludo_check_pending_path(c, id, "", id);
        }
        c->facts[id].ref = LUDO_REF_FACADE_VALUE;
        c->facts[id].index = value;
        return ludo_check_signature_type_of(c, ludo_facade_values[value].type);
    }
    if (kind_of(c, name) != LUDO_AST_MEMBER) {
        return ludo_check_pending_path(c, id, "", id);
    }
    ludo_type_id type = ludo_check_facade_enum(c, name);
    if (type == 0) {
        type = ludo_check_expr(c, name, 0);
        return soft(c, type) ? type : select_member(c, id, type);
    }
    const char *const *variants = ludo_facade_types[type_at(c, type)->facade].variants;
    for (uint32_t i = 0; variants[i] != NULL; i++) {
        if (named(c, id, variants[i])) {
            c->facts[id].ref = LUDO_REF_FACADE_VARIANT;
            c->facts[id].index = i;
            return type;
        }
    }
    ludo_check_report(c, id, "bootstrap:check-unknown-variant", "the type declares no such variant",
                      id);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id check_member(checker *c, ludo_node_id id) {
    ludo_node_id receiver = first(c, id);
    if (ludo_check_rooted(c, receiver)) {
        return check_facade_value(c, id);
    }
    ludo_node_id decl = ludo_check_type_receiver(c, receiver);
    if (decl != 0) {
        c->facts[receiver].ref = LUDO_REF_DECL;
        c->facts[receiver].target = decl;
        return ludo_check_variant_ref(c, id, decl, false);
    }
    const ludo_binding *bound = ludo_check_module_receiver(c, receiver);
    if (bound != NULL) {
        decl = ludo_check_qualified(c, bound, receiver, id);
        return decl != 0 ? ludo_check_decl_value(c, id, decl) : simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = ludo_check_expr(c, receiver, 0);
    if (c->chain[receiver] && !soft(c, type)) {
        /* Inside a ?. chain the link applies to the present value and the
           whole chain stays optional (ch2 9.8). */
        ludo_type_id link = select_member(c, id, type_at(c, type)->inner);
        c->chain[id] = true;
        return soft(c, link) ? link : ludo_check_wrap(c, LUDO_TYPE_OPTIONAL, link);
    }
    return select_member(c, id, type);
}

static ludo_type_id check_optional_member(checker *c, ludo_node_id id) {
    ludo_node_id receiver = first(c, id);
    ludo_type_id type = ludo_check_expr(c, receiver, 0);
    if (soft(c, type)) {
        return type;
    }
    if (tkind(c, type) != LUDO_TYPE_OPTIONAL) {
        ludo_check_report(c, id, "bootstrap:check-mismatch", "`?.` needs a ?T on its left", id);
        return simple(LUDO_TYPE_INVALID);
    }
    c->chain[id] = true;
    ludo_type_id link = select_member(c, id, type_at(c, type)->inner);
    return soft(c, link) ? link : ludo_check_wrap(c, LUDO_TYPE_OPTIONAL, link);
}

/* The root binding of a place: ident, through member, index and group. */
ludo_node_id ludo_check_place_root(const checker *c, ludo_node_id id, bool *marked) {
    for (;;) {
        ludo_ast_kind kind = kind_of(c, id);
        if (kind == LUDO_AST_MARK) {
            *marked = true;
        } else if (kind == LUDO_AST_IDENT) {
            return id;
        } else if (kind != LUDO_AST_MEMBER && kind != LUDO_AST_BRACKET && kind != LUDO_AST_GROUP &&
                   kind != LUDO_AST_DEREF) {
            return 0;
        }
        id = first(c, id);
    }
}

/* ch6 4.3.7.3: the place is a channel of a Color, which is only read: reported, and no mark helps.
 */
bool ludo_check_report_channel_written(checker *c, ludo_node_id place) {
    while (kind_of(c, place) == LUDO_AST_GROUP) {
        place = first(c, place);
    }
    if (c->facts[place].ref != LUDO_REF_CHANNEL) {
        return false;
    }
    ludo_check_report(c, place, "bootstrap:check-immutable",
                      "a colour's channels are only read: make the changed colour with `$.rgba8`",
                      place);
    return true;
}

/* ch5 2.6 */
void ludo_check_report_constant(checker *c, ludo_node_id at_node, ludo_node_id name) {
    ludo_check_report(
        c, at_node, "bootstrap:check-immutable",
        "a top-level binding is a constant in the frame: keep what changes in a `persist`", name);
}

/* A const, of this module or of another, and no local that hides it. */
bool ludo_check_names_const(checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_MEMBER) {
        const ludo_binding *bound = ludo_check_module_receiver(c, first(c, id));
        return bound != NULL &&
               kind_of(c, ludo_check_lookup_in(c, bound->module, id)) == LUDO_AST_CONST;
    }
    return kind_of(c, id) == LUDO_AST_IDENT && ludo_check_lookup_local(c, id) == NULL &&
           kind_of(c, ludo_check_lookup_decl(c, id)) == LUDO_AST_CONST;
}

/* A mark (ch1 7.10) rides a root binding declared with ! (ch2 12.2). */
static ludo_type_id check_mark(checker *c, ludo_node_id id) {
    ludo_node_id operand = first(c, id);
    ludo_ast_kind kind = kind_of(c, operand);
    if (kind == LUDO_AST_MEMBER || kind == LUDO_AST_OPTIONAL_MEMBER || kind == LUDO_AST_BRACKET ||
        kind == LUDO_AST_DEREF) {
        /* ch1 7.10, 7.10a: the mark rides the root, before any other suffix. */
        bool marked = false;
        ludo_check_report(c, id, "bootstrap:check-misplaced-mark",
                          "the mutation mark belongs on the root, before any other suffix",
                          ludo_check_place_root(c, operand, &marked));
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = ludo_check_expr(c, operand, 0);
    if (soft(c, type)) {
        return type;
    }
    local *entry =
        kind_of(c, operand) == LUDO_AST_IDENT ? ludo_check_lookup_local(c, operand) : NULL;
    if (entry == NULL && ludo_check_names_const(c, operand)) {
        ludo_check_report(c, id, "bootstrap:check-immutable",
                          "the mark needs a binding or parameter declared with !", operand);
        return simple(LUDO_TYPE_INVALID);
    }
    if (entry == NULL) {
        return ludo_check_pending(
            c, id,
            "`!` on a value that has no name"); /* a mark on a call, say: no rule covers it */
    }
    if (entry->constant) {
        ludo_check_report_constant(c, id, operand);
    } else if (!entry->mutable_place) {
        ludo_check_report(c, id, "bootstrap:check-immutable",
                          "the mark needs a binding or parameter declared with !", operand);
    }
    ludo_check_kill(c, entry->def, operand, DEAD_MARKED); /* ch3 7.1 */
    return type;
}

/* ch2 10.8-10.9, 10.13: the three tails, each yielding the success type. */
static ludo_type_id check_rescue(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id operand = first(c, id);
    ludo_node_id tail = next(c, operand);
    ludo_type_id type = ludo_check_expr(c, operand, expected);
    ludo_node_id call = operand;
    while (kind_of(c, call) == LUDO_AST_GROUP) {
        call = first(c, call);
    }
    if (c->persist != 0 && kind_of(c, call) == LUDO_AST_CALL &&
        c->facts[first(c, call)].ref == LUDO_REF_LIST_FROM) {
        /* ch3 11.10, ch5 4.6.3 */
        ludo_check_report(
            c, id, "bootstrap:check-persist-rescue",
            "an allocation that fails in a `persist` initialiser is a fault, so `rescue` "
            "handles nothing here",
            c->persist);
        return simple(LUDO_TYPE_INVALID);
    }
    if (soft(c, type)) {
        return type;
    }
    if (tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        ludo_check_report_type(c, operand, "bootstrap:check-rescue-on-optional",
                               "`rescue` handles failure; this is ?T, handled with `or` or a bind",
                               type);
        return simple(LUDO_TYPE_INVALID);
    }
    if (tkind(c, type) != LUDO_TYPE_FALLIBLE) {
        ludo_check_report(c, operand, "bootstrap:check-not-fallible",
                          "`rescue` applies only where a fallible value is produced", operand);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id inner = type_at(c, type)->inner;
    ludo_type_id error = type_at(c, type)->error;
    ludo_ast_kind kind = kind_of(c, tail);
    if (kind == LUDO_AST_RETURN) {
        /* ch1 7.14.1: bare propagation; ch2 10.7: into the same set only. */
        if (c->top_level) {
            ludo_check_exit(c, tail);
            return inner;
        }
        if (soft(c, c->result) || tkind(c, c->result) == LUDO_TYPE_UNIT) {
            return inner; /* ch2 10.8.1: with nothing to return, it only leaves */
        }
        if (tkind(c, c->result) != LUDO_TYPE_FALLIBLE) {
            ludo_check_report(
                c, tail, "bootstrap:check-propagation",
                "`rescue return` propagates the failure, so a function that returns a value "
                "must be fallible",
                0);
        } else if (type_at(c, c->result)->error != error) {
            ludo_check_report(c, operand, "bootstrap:check-error-set-mismatch",
                              "propagation keeps the error set; convert it explicitly", operand);
        }
    } else if (kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE) {
        ludo_check_jump(c, tail);
    } else if (kind == LUDO_AST_HANDLER) {
        scope outer = ludo_check_enter_scope(c);
        ludo_check_bind(c, tail, error, false, false);
        ludo_node_id block = first(c, tail);
        ludo_check_block(c, block);
        ludo_check_leave_scope(c, outer);
        if (!ludo_check_block_diverges(c, block)) {
            ludo_check_report(c, tail, "bootstrap:check-handler-falls-through",
                              "a handler block must diverge: it has no value to yield", tail);
        }
    } else {
        ludo_type_id got = ludo_check_expr(c, tail, inner);
        if (!ludo_check_assignable(c, got, inner)) {
            ludo_check_report(c, tail, "bootstrap:check-mismatch",
                              "the default does not have the success type", tail);
        }
    }
    return inner;
}

bool ludo_check_is_range(const checker *c, ludo_node_id id) {
    while (kind_of(c, id) == LUDO_AST_GROUP) {
        id = first(c, id);
    }
    return kind_of(c, id) == LUDO_AST_BINARY &&
           (token_kind(c, id) == LUDO_TOK_RANGE || token_kind(c, id) == LUDO_TOK_REV_RANGE);
}

/* What may take types in brackets: a function or a type of the program's own. */
bool ludo_check_names_generic(checker *c, ludo_node_id base) {
    if (ludo_check_names_const(c, base)) {
        return false;
    }
    if (kind_of(c, base) == LUDO_AST_IDENT) {
        const ludo_node_id decl =
            ludo_check_lookup_local(c, base) == NULL ? ludo_check_lookup_decl(c, base) : 0;
        return decl != 0 && kind_of(c, decl) != LUDO_AST_PERSIST;
    }
    return kind_of(c, base) == LUDO_AST_MEMBER &&
           ludo_check_module_receiver(c, first(c, base)) != NULL &&
           ludo_check_find_qualified(c, first(c, base), base) != 0;
}

/* xs[i] and xs[a..<b] (ch3 6.10-6.11). A declaration indexed is a constant's
   element, or a generic being instantiated, which is a later band's. A persist
   is a local where it may be named, and an error where it may not. */
static ludo_type_id check_index(checker *c, ludo_node_id id) {
    ludo_node_id base = first(c, id);
    ludo_node_id index = first(c, next(c, base));
    if (ludo_check_names_generic(c, base)) {
        return ludo_check_pending(c, id, "types written out after a name");
    }
    ludo_type_id type = ludo_check_expr(c, base, 0);
    if (soft(c, type)) {
        return type;
    }
    if (!reads_items(c, type)) {
        ludo_check_report_type(c, id, "bootstrap:check-index", "this type has no elements to index",
                               type);
        return simple(LUDO_TYPE_INVALID);
    }
    if (index == 0 || next(c, index) != 0) {
        ludo_check_report(c, id, "bootstrap:check-index", "an index is one value", base);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id element = has_elements(c, type) ? type_at(c, type)->inner : simple(LUDO_TYPE_U8);
    ludo_type_id place = simple(LUDO_TYPE_USIZE);
    size_t since = c->event_count;
    ludo_type_id got = ludo_check_expr(
        c, index,
        ludo_check_is_range(c, index) ? ludo_check_wrap(c, LUDO_TYPE_RANGE, place) : place);
    ludo_check_view_kept(c, base, since);
    if (soft(c, got)) {
        return got;
    }
    if (tkind(c, got) == LUDO_TYPE_REV_RANGE) {
        /* ch1 7.7.3 */
        ludo_check_report(c, index, "bootstrap:check-index", "a descending range does not slice",
                          base);
        return simple(LUDO_TYPE_INVALID);
    }
    if (tkind(c, got) == LUDO_TYPE_RANGE && type_at(c, got)->inner == place) {
        return ludo_check_wrap(c, LUDO_TYPE_VIEW, element);
    }
    if (got != place) {
        ludo_check_report_type(c, index, "bootstrap:check-index",
                               "an index is a usize", /* ch2 2.3 */
                               tkind(c, got) == LUDO_TYPE_RANGE ? type_at(c, got)->inner : got);
        return simple(LUDO_TYPE_INVALID);
    }
    return element;
}

static ludo_type_id check_expr_kind(checker *c, ludo_node_id id, ludo_type_id expected) {
    switch (kind_of(c, id)) {
    case LUDO_AST_LITERAL:
        return ludo_check_literal(c, id, expected);
    case LUDO_AST_IDENT:
        return check_ident(c, id, expected);
    case LUDO_AST_GROUP:
        return ludo_check_expr(c, first(c, id), expected);
    case LUDO_AST_BINARY:
        return ludo_check_binary(c, id, expected);
    case LUDO_AST_UNARY:
        return ludo_check_unary(c, id, expected);
    case LUDO_AST_MEMBER:
        return check_member(c, id);
    case LUDO_AST_OPTIONAL_MEMBER:
        return check_optional_member(c, id);
    case LUDO_AST_CALL:
        return ludo_check_call(c, id, expected);
    case LUDO_AST_MARK:
        return check_mark(c, id);
    case LUDO_AST_RESCUE:
        return check_rescue(c, id, expected);
    case LUDO_AST_DISCARD:
        ludo_check_report(c, id, "bootstrap:check-discard-value",
                          "`_` discards a value and is never one", id);
        return simple(LUDO_TYPE_INVALID);
    case LUDO_AST_ERROR:
        return simple(LUDO_TYPE_INVALID); /* reported by the parser */
    case LUDO_AST_CAST:
        return ludo_check_cast(c, id);
    case LUDO_AST_BRACKET:
        return check_index(c, id);
    case LUDO_AST_AGGREGATE:
        return ludo_check_aggregate(c, id, expected);
    case LUDO_AST_DEREF:
    case LUDO_AST_ROOT:
    case LUDO_AST_NAMED_ITEM:
    case LUDO_AST_KEYED_ITEM:
    case LUDO_AST_HANDLER:
    case LUDO_AST_FALLIBLE_TYPE:
    case LUDO_AST_MODULE:
    case LUDO_AST_EXPLICIT:
    case LUDO_AST_LIBRARY:
    case LUDO_AST_USE:
    case LUDO_AST_ATTRIBUTE:
    case LUDO_AST_TYPE_DECL:
    case LUDO_AST_CONST:
    case LUDO_AST_FN:
    case LUDO_AST_EXTERN_FN:
    case LUDO_AST_EXTERN_ITEM:
    case LUDO_AST_PERSIST:
    case LUDO_AST_FRAME:
    case LUDO_AST_IMPL:
    case LUDO_AST_GENERIC_PARAMS:
    case LUDO_AST_GENERIC_PARAM:
    case LUDO_AST_CONSTRAINTS:
    case LUDO_AST_PARAMS:
    case LUDO_AST_PARAM:
    case LUDO_AST_RETURNS:
    case LUDO_AST_STRUCT:
    case LUDO_AST_FIELD:
    case LUDO_AST_ENUM:
    case LUDO_AST_VARIANT:
    case LUDO_AST_DISTINCT:
    case LUDO_AST_INTERFACE:
    case LUDO_AST_FN_TYPE:
    case LUDO_AST_NAMED_TYPE:
    case LUDO_AST_GENERIC_ARGS:
    case LUDO_AST_OPTIONAL_TYPE:
    case LUDO_AST_POINTER_TYPE:
    case LUDO_AST_VIEW_TYPE:
    case LUDO_AST_ARRAY_TYPE:
    case LUDO_AST_MUTABLE_TYPE:
    case LUDO_AST_BLOCK:
    case LUDO_AST_LET:
    case LUDO_AST_BINDINGS:
    case LUDO_AST_ASSIGN:
    case LUDO_AST_COMPOUND_ASSIGN:
    case LUDO_AST_EXPR_STMT:
    case LUDO_AST_TAIL:
    case LUDO_AST_RETURN:
    case LUDO_AST_BREAK:
    case LUDO_AST_CONTINUE:
    case LUDO_AST_DEFER:
    case LUDO_AST_MODIFIER:
    case LUDO_AST_IF:
    case LUDO_AST_BRANCH:
    case LUDO_AST_WHILE:
    case LUDO_AST_FOR:
    case LUDO_AST_BIND_CONDITION:
    case LUDO_AST_UNSAFE:
    case LUDO_AST_MATCH:
    case LUDO_AST_ARM:
    case LUDO_AST_PATTERN_IDENT:
    case LUDO_AST_PATTERN_VARIANT:
    case LUDO_AST_PATTERN_QUALIFIED:
    case LUDO_AST_PATTERN_STRUCT:
    case LUDO_AST_PATTERN_FIELD:
    case LUDO_AST_PATTERN_LITERAL:
    case LUDO_AST_PATTERN_DISCARD:
        /* Dereferences and the bare $. root are later bands'. */
        break;
    }
    return kind_of(c, id) == LUDO_AST_DEREF ? ludo_check_pending(c, id, "a dereference with `^`")
                                            : ludo_check_pending_named(c, id, "", words_of(c, id));
}

/* An expression in one of the two places a returned group may appear. */
ludo_type_id ludo_check_grouped(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_type_id type = check_expr_kind(c, id, expected);
    if (tkind(c, type) == LUDO_TYPE_PENDING) {
        ludo_check_pending_use(c, id, type); /* it depends on what a later band decides */
    }
    c->facts[id].type = type;
    return type;
}

ludo_type_id ludo_check_expr(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_type_id type = ludo_check_grouped(c, id, expected);
    if (tkind(c, type) == LUDO_TYPE_GROUP) {
        /* ch3 14.1-14.2 */
        ludo_check_report(
            c, id, "bootstrap:check-group",
            "a returned group has no type: destructure it, `a, b := f()`, or return it", id);
        type = simple(LUDO_TYPE_INVALID);
        c->facts[id].type = type;
    }
    return type;
}
