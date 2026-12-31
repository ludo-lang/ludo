/* A type as a program writes it, resolved: named, applied, of a function, with
   a length. The types of `$.` (ch6) are found here too, in the tables of
   facades.c. */
#include "checker.h"

static ludo_type_id resolve_fallible(checker *c, ludo_node_id id);

ludo_type_id ludo_check_nominal(checker *c, ludo_node_id decl) {
    ludo_node_id body = 0;
    for (ludo_node_id it = first(c, decl); it != 0; it = next(c, it)) {
        body = it;
    }
    ludo_ast_kind kind = kind_of(c, body);
    if (kind == LUDO_AST_INTERFACE) {
        return ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_INTERFACE, .decl = decl});
    }
    if (child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS) != 0) {
        return ludo_check_pending_named(
            c, decl, "the generic type ",
            words_of(c, decl)); /* a generic struct or enum of the program's own */
    }
    if (kind == LUDO_AST_STRUCT) {
        return ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_STRUCT, .decl = decl});
    }
    if (kind == LUDO_AST_ENUM) {
        return ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_ENUM, .decl = decl});
    }
    if (kind == LUDO_AST_DISTINCT) {
        /* The base is settled after the type pass (settle_distinct). */
        return ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_DISTINCT, .decl = decl});
    }
    if (kind == LUDO_AST_ERROR) {
        return simple(LUDO_TYPE_INVALID);
    }
    return ludo_check_pending_named(c, decl, "the type alias ",
                                    words_of(c, decl)); /* a type-expression body (an alias) */
}

/* ch2 6.4: an interface appears only in a constraint position. */
static ludo_type_id not_an_interface(checker *c, ludo_node_id decl, ludo_node_id head) {
    if (tkind(c, c->facts[decl].type) != LUDO_TYPE_INTERFACE) {
        return 0;
    }
    ludo_check_report(c, head, "bootstrap:check-interface-as-type",
                      "an interface is a constraint only, never a type", head);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id resolve_head(checker *c, ludo_node_id id, ludo_node_id head);

/* ch3 6.3: a view is stored nowhere, and an element is a stored place. ch3
   9.7: nor is the frame's arena. */
ludo_type_id ludo_check_stored(checker *c, ludo_node_id id, ludo_node_id subject,
                               ludo_type_id type) {
    ludo_type_id held = tkind(c, type) == LUDO_TYPE_OPTIONAL ? type_at(c, type)->inner : type;
    if (is_facade(c, held, LUDO_FACADE_SCRATCH)) {
        ludo_check_report(c, id, "bootstrap:check-stored-scratch",
                          "the frame's arena is never stored: take it as a parameter", subject);
        return simple(LUDO_TYPE_INVALID);
    }
    if (!ludo_check_carries_view(c, type)) {
        return type;
    }
    ludo_check_report(
        c, id, "bootstrap:check-stored-view",
        "a view is never stored: keep the container, or a handle, and take the view there",
        subject);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id resolve_text_buffer(checker *c, ludo_node_id head, ludo_node_id args);

/* A generic type applied to its arguments: List[T], Handle[T] and TextBuf[N]
   are the prelude's (ch3 4.3, 10.3, ch2 17.6); the rest are later bands'. */
static ludo_type_id resolve_applied(checker *c, ludo_node_id head, ludo_node_id args) {
    ludo_node_id decl = kind_of(c, head) == LUDO_AST_IDENT ? ludo_check_lookup_decl(c, head) : 0;
    if (kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
        ludo_type_id refused = not_an_interface(c, decl, head);
        return refused != 0 ? refused : ludo_check_pending_with(c, head, decl);
    }
    if (decl == 0 && ludo_check_lookup_binding(c, head) != NULL) {
        return resolve_head(c, head, head); /* a module applied: not a type */
    }
    if (decl == 0 && named(c, head, "TextBuf")) {
        return resolve_text_buffer(c, head, args);
    }
    bool list = named(c, head, "List");
    if (decl != 0 || kind_of(c, head) != LUDO_AST_IDENT || !(list || named(c, head, "Handle"))) {
        return ludo_check_pending_named(c, head, "", words_of(c, head)); /* Map[K, V] */
    }
    ludo_node_id element = first(c, args);
    if (element == 0 || next(c, element) != 0) {
        ludo_check_report(c, head, "bootstrap:check-arity", "this type takes one type argument",
                          head);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id inner = ludo_check_stored(c, element, 0, ludo_check_resolve_type(c, element));
    return soft(c, inner) ? inner
                          : ludo_check_wrap(c, list ? LUDO_TYPE_LIST : LUDO_TYPE_HANDLE, inner);
}

/* ---- The root (ch6), whose tables are facades.c ---------------------------- */

void ludo_check_append_facade_type(spelling *out, ludo_facade_type id) {
    const char *module = ludo_facade_types[id].module;
    if (module != NULL) {
        ludo_check_append(out, "$.", 2);
        ludo_check_append(out, module, strlen(module));
        ludo_check_append(out, ".", module[0] != '\0' ? 1 : 0);
    }
    ludo_check_append(out, ludo_facade_types[id].name, strlen(ludo_facade_types[id].name));
}

ludo_type_id ludo_check_facade_type(checker *c, ludo_facade_type id) {
    ludo_type_kind base = ludo_facade_types[id].base;
    return ludo_check_intern(
        c, (ludo_type){.kind = base != LUDO_TYPE_NONE ? LUDO_TYPE_DISTINCT : LUDO_TYPE_FACADE,
                       .inner = simple(base),
                       .facade = id});
}

ludo_type_id ludo_check_signature_type_of(checker *c, ludo_signature_type type) {
    if (type.kind == LUDO_TYPE_FACADE || type.kind == LUDO_TYPE_DISTINCT) {
        return ludo_check_facade_type(c, (ludo_facade_type)type.of);
    }
    if (type.kind == LUDO_TYPE_EXTERN) {
        return ludo_check_intern(
            c, (ludo_type){.kind = LUDO_TYPE_EXTERN, .extern_class = (ludo_extern_class)type.of});
    }
    if (type.kind == LUDO_TYPE_FALLIBLE) {
        ludo_type_id error = ludo_check_facade_type(c, (ludo_facade_type)type.of);
        return ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE,
                                                .inner = simple(LUDO_TYPE_UNIT),
                                                .error = error});
    }
    if (type.kind == LUDO_TYPE_OPTIONAL && type.of == LUDO_TYPE_FACADE) {
        return ludo_check_wrap(c, LUDO_TYPE_OPTIONAL, ludo_check_facade_type(c, LUDO_FACADE_VOICE));
    }
    if (type.kind == LUDO_TYPE_OPTIONAL) {
        const ludo_type_id of = simple((ludo_type_kind)type.of);
        return ludo_check_wrap(c, LUDO_TYPE_OPTIONAL,
                               type.of == LUDO_TYPE_U8 ? ludo_check_wrap(c, LUDO_TYPE_VIEW, of)
                                                       : of);
    }
    return type.kind < LUDO_TYPE_FIXED_COUNT
               ? simple(type.kind)
               : ludo_check_wrap(c, type.kind, simple((ludo_type_kind)type.of));
}

/* The type of this name in a module, the root ("") or the prelude (NULL), or 0. */
ludo_type_id ludo_check_find_facade_type(checker *c, const char *module, ludo_node_id module_node,
                                         ludo_node_id name) {
    for (size_t i = 0; i < LUDO_FACADE_TYPE_COUNT; i++) {
        const char *own = ludo_facade_types[i].module;
        bool here = module_node != 0 ? own != NULL && own[0] != '\0' && named(c, module_node, own)
                                     : (own == NULL) == (module == NULL) &&
                                           (own == NULL || strcmp(own, module) == 0);
        if (here && named(c, name, ludo_facade_types[i].name)) {
            return ludo_check_facade_type(c, (ludo_facade_type)i);
        }
    }
    return 0;
}

/* The field of this name in a facade struct, with its type, or false. */
bool ludo_check_find_facade_field(checker *c, ludo_facade_type owner, ludo_node_id name,
                                  uint32_t *index, ludo_type_id *type) {
    uint64_t fields = ludo_facade_types[owner].required | ludo_facade_types[owner].defaulted;
    for (uint32_t i = 0; i < LUDO_FIELD_COUNT; i++) {
        if ((fields & ludo_facade_field_bit(i)) != 0 &&
            named(c, name, ludo_facade_fields[i].name)) {
            *index = i;
            *type = ludo_check_signature_type_of(c, ludo_facade_fields[i].type);
            if (ludo_facade_field_is_optional(owner, i)) {
                *type = ludo_check_wrap(c, LUDO_TYPE_OPTIONAL, *type);
            }
            return true;
        }
    }
    return false;
}

/* `$.Name` in type position. */
static ludo_type_id resolve_blessed(checker *c, ludo_node_id id, ludo_node_id name) {
    if (named(c, name, "vec2")) {
        return simple(LUDO_TYPE_VEC2);
    }
    if (named(c, name, "ivec2")) {
        return simple(LUDO_TYPE_IVEC2);
    }
    ludo_type_id type = ludo_check_find_facade_type(c, "", 0, name);
    return type != 0 ? type : ludo_check_pending_path(c, id, "", id);
}

/* `$.module.Name` in type position. */
static ludo_type_id resolve_facade_type(checker *c, ludo_node_id id, ludo_node_id module,
                                        ludo_node_id name) {
    /* What an extern item of the class is (ch5 8.1, ch6 8.2.2), or a facade's own. */
    static const struct {
        const char *module;
        const char *name;
        ludo_extern_class class_id;
    } declared[] = {{"graphics", "Image", LUDO_EXTERN_IMAGE},
                    {"graphics", "Font", LUDO_EXTERN_FONT},
                    {"storage", "Slot", LUDO_EXTERN_STORAGE},
                    {"storage", "Folder", LUDO_EXTERN_FOLDER}};
    for (size_t i = 0; i < sizeof declared / sizeof declared[0]; i++) {
        if (named(c, module, declared[i].module) && named(c, name, declared[i].name)) {
            return ludo_check_signature_type_of(
                c, (ludo_signature_type){LUDO_TYPE_EXTERN, declared[i].class_id});
        }
    }
    ludo_type_id type = ludo_check_find_facade_type(c, NULL, module, name);
    return type != 0 ? type : ludo_check_pending_path(c, id, "", id);
}

/* module.Name in type position. args: it is applied to type arguments, and a
   generic type of a program's own is a later band's. */
static ludo_type_id resolve_qualified(checker *c, ludo_node_id id, ludo_node_id receiver,
                                      ludo_node_id name, bool args) {
    const ludo_binding *bound = ludo_check_lookup_binding(c, receiver);
    if (bound == NULL) {
        if (ludo_check_lookup_decl(c, receiver) == 0 && ludo_check_in_unread_prelude(c, receiver)) {
            return ludo_check_pending_named(c, receiver, "", words_of(c, receiver));
        }
        if (token_kind(c, receiver) == LUDO_TOK_IDENT) {
            ludo_check_report(c, receiver, "bootstrap:check-unknown-module",
                              "a type is qualified by a module this file uses", receiver);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_node_id decl = ludo_check_qualified(c, bound, receiver, name);
    if (decl == 0) {
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[id].ref = LUDO_REF_DECL;
    c->facts[id].target = decl;
    if (kind_of(c, decl) != LUDO_AST_TYPE_DECL) {
        ludo_check_report(c, name, "bootstrap:check-not-a-type", "this names a value, not a type",
                          name);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id refused = not_an_interface(c, decl, name);
    return refused != 0 ? refused
           : args       ? ludo_check_pending_with(c, name, decl)
                        : c->facts[decl].type;
}

static ludo_type_id resolve_named(checker *c, ludo_node_id id) {
    ludo_node_id head = first(c, id);
    ludo_node_id args = child_of_kind(c, id, LUDO_AST_GENERIC_ARGS);
    ludo_node_id name = head != 0 ? next(c, head) : 0;
    if (args != 0 && name == args) {
        return resolve_applied(c, head, args);
    }
    if (kind_of(c, head) == LUDO_AST_ROOT) {
        ludo_node_id second = name != 0 ? next(c, name) : 0;
        return name == 0 || (second != 0 && next(c, second) != 0)
                   ? ludo_check_pending_path(c, id, "", id)
               : second == 0 ? resolve_blessed(c, id, name)
                             : resolve_facade_type(c, id, name, second);
    }
    if (head == 0) {
        return ludo_check_pending_path(c, id, "", id);
    }
    if (name == 0) {
        return resolve_head(c, id, head);
    }
    if (next(c, name) != args) {
        /* ch4 3.4.1: there is no nested spelling. The module declares no
           module, and what it does declare holds no further name. */
        if (resolve_qualified(c, id, head, name, false) != simple(LUDO_TYPE_INVALID)) {
            ludo_check_report(c, next(c, name), "bootstrap:check-unknown-name",
                              "this module declares no such name", next(c, name));
        }
        return simple(LUDO_TYPE_INVALID);
    }
    return resolve_qualified(c, id, head, name, args != 0);
}

static const struct {
    const char *name;
    ludo_type_kind kind;
} primitives[] = {
    {"bool", LUDO_TYPE_BOOL},     {"i8", LUDO_TYPE_I8},         {"i16", LUDO_TYPE_I16},
    {"i32", LUDO_TYPE_I32},       {"i64", LUDO_TYPE_I64},       {"u8", LUDO_TYPE_U8},
    {"u16", LUDO_TYPE_U16},       {"u32", LUDO_TYPE_U32},       {"u64", LUDO_TYPE_U64},
    {"usize", LUDO_TYPE_USIZE},   {"f32", LUDO_TYPE_F32},       {"f64", LUDO_TYPE_F64},
    {"string", LUDO_TYPE_STRING}, {"Target", LUDO_TYPE_TARGET},
};

/* One unqualified name in type position. A generic argument is written in
   the neutral bracket shape (ch1 9.8), so there it is a bare ident. */
static ludo_type_id resolve_head(checker *c, ludo_node_id id, ludo_node_id head) {
    ludo_node_id generic = ludo_check_lookup_generic(c, head);
    if (generic != 0) {
        c->facts[id].ref = LUDO_REF_GENERIC;
        c->facts[id].target = generic;
        return c->facts[generic].type;
    }
    ludo_node_id decl = ludo_check_lookup_decl(c, head);
    if (decl != 0 && kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
        c->facts[id].ref = LUDO_REF_DECL;
        c->facts[id].target = decl;
        ludo_type_id refused = not_an_interface(c, decl, head);
        return refused != 0 ? refused : c->facts[decl].type;
    }
    if (decl != 0) {
        ludo_check_report(c, head, "bootstrap:check-not-a-type", "this names a value, not a type",
                          head);
        return simple(LUDO_TYPE_INVALID);
    }
    const ludo_binding *bound = ludo_check_lookup_binding(c, head);
    if (bound != NULL) {
        if (bound->module != 0) {
            ludo_check_report(c, head, "bootstrap:check-not-a-type",
                              "this names a module, not a type", head);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    for (size_t i = 0; i < sizeof primitives / sizeof primitives[0]; i++) {
        if (named(c, head, primitives[i].name)) {
            return simple(primitives[i].kind);
        }
    }
    ludo_type_id prelude = ludo_check_find_facade_type(c, NULL, 0, head);
    if (prelude != 0) {
        return prelude;
    }
    if (ludo_check_in_unread_prelude(c, head)) {
        return ludo_check_pending_named(c, head, "", words_of(c, head));
    }
    if (ludo_check_find_facade_type(c, "", 0, head) != 0) {
        ludo_check_report(c, head, "bootstrap:check-unknown-type",
                          "a standard-library type is written with its `$.` path",
                          head); /* ch6 12.4.3 */
        return simple(LUDO_TYPE_INVALID);
    }
    if (token_kind(c, head) != LUDO_TOK_IDENT) {
        return simple(LUDO_TYPE_INVALID); /* no name was read; reported by the parser */
    }
    ludo_check_report(c, head, "bootstrap:check-unknown-type", "no type has this name", head);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id resolve_fn_type(checker *c, ludo_node_id id) {
    ludo_node_id params = first(c, id);
    ludo_type_id buffer[16];
    uint32_t marks = 0;
    size_t count = 0;
    for (ludo_node_id it = first(c, params); it != 0; it = next(c, it)) {
        if (count == sizeof buffer / sizeof buffer[0]) {
            return ludo_check_pending(c, id, "a function type with more than 16 parameters");
        }
        marks |= kind_of(c, it) == LUDO_AST_MUTABLE_TYPE ? 1u << count : 0u;
        buffer[count++] = ludo_check_resolve_type(c, it);
    }
    ludo_node_id result = params != 0 ? next(c, params) : 0;
    ludo_type_id result_type =
        result != 0 ? ludo_check_resolve_type(c, result) : simple(LUDO_TYPE_UNIT);
    return ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_FN,
                                            .inner = result_type,
                                            .params = buffer,
                                            .param_count = count,
                                            .marks = marks});
}

/* ch2 10.6, 10.6.0a, 10.6.1: the set named, or the file's one error set. */
static ludo_type_id resolve_fallible(checker *c, ludo_node_id id) {
    ludo_node_id success = first(c, id);
    ludo_node_id named_set = next(c, success);
    ludo_type_id inner = ludo_check_resolve_type(c, success);
    ludo_type_id error;
    if (named_set != 0) {
        error = ludo_check_resolve_type(c, named_set);
        bool closed = tkind(c, error) == LUDO_TYPE_FACADE &&
                      ludo_facade_types[type_at(c, error)->facade].variants != NULL;
        if (!soft(c, error) && tkind(c, error) != LUDO_TYPE_ENUM && !closed) {
            ludo_check_report(c, named_set, "bootstrap:check-not-an-error-set",
                              "an error set is a declared enum", named_set);
            return simple(LUDO_TYPE_INVALID);
        }
    } else if (scope_of(c, id)->prelude_error_set) {
        return ludo_check_pending(c, id,
                                  "a bare `rescue` in a file that also names an error set of the "
                                  "language"); /* a bare `rescue` beside `rescue OutOfMemory` */
    } else if (scope_of(c, id)->error_set == 0) {
        ludo_check_report(
            c, id, "bootstrap:check-no-error-set",
            "no signature in this file names an error set for a bare `rescue` to denote", 0);
        return simple(LUDO_TYPE_INVALID);
    } else if (scope_of(c, id)->second_error_set != 0) {
        ludo_check_report(c, id, "bootstrap:check-ambiguous-error-set",
                          "a bare `rescue` could denote either error set",
                          scope_of(c, id)->error_set);
        ludo_check_report(c, id, "bootstrap:check-ambiguous-error-set",
                          "a bare `rescue` could denote either error set",
                          scope_of(c, id)->second_error_set);
        return simple(LUDO_TYPE_INVALID);
    } else {
        error = c->facts[scope_of(c, id)->error_set].type;
    }
    if (soft(c, inner) || soft(c, error)) {
        return soft(c, inner) ? inner : error;
    }
    if (inner == error) {
        ludo_check_report(
            c, id, "bootstrap:check-ambiguous-fallible",
            "the success and error types are the same, so a returned value is ambiguous", success);
        return simple(LUDO_TYPE_INVALID);
    }
    return ludo_check_intern(
        c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE, .inner = inner, .error = error});
}

static bool mentions_generic(const checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_IDENT && ludo_check_lookup_generic(c, id) != 0) {
        return true;
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (mentions_generic(c, it)) {
            return true;
        }
    }
    return false;
}

/* A PENDING declaration that an expression names, or 0. */
static ludo_node_id names_pending(const checker *c, ludo_node_id id) {
    ludo_node_id decl = kind_of(c, id) == LUDO_AST_IDENT ? ludo_check_lookup_decl(c, id)
                        : kind_of(c, id) == LUDO_AST_MEMBER
                            ? ludo_check_find_qualified(c, first(c, id), id)
                            : 0;
    if (c->facts[decl].state == LUDO_CHECK_PENDING) {
        return decl;
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        const ludo_node_id found = names_pending(c, it);
        if (found != 0) {
            return found;
        }
    }
    return 0;
}

/* The N of [N]T and TextBuf[N]: a usize that folds (ch2 2.3, ch4 12.9), or a
   value parameter written bare (ch1 10.4), which is a later band's. Returns
   USIZE with *value set, or the type that says why there is none. */
static ludo_type_id resolve_length(checker *c, ludo_node_id length, uint64_t *value) {
    if (mentions_generic(c, length)) {
        if (kind_of(c, length) == LUDO_AST_IDENT) {
            return ludo_check_pending(c, length, "an array length that is a value parameter");
        }
        ludo_check_report(c, length, "bootstrap:check-value-parameter",
                          "a value parameter is an array length only on its own", 0);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = ludo_check_constant(c, length, simple(LUDO_TYPE_USIZE));
    if (!ludo_check_foldable(c, length)) {
        ludo_check_report(c, length, "bootstrap:check-not-constant",
                          "an array length folds from literals, constants and operators only",
                          length);
        return simple(LUDO_TYPE_INVALID);
    }
    if (soft(c, type)) {
        return type;
    }
    if (type != simple(LUDO_TYPE_USIZE)) {
        ludo_check_report_type(c, length, "bootstrap:check-mismatch", "an array length is a usize",
                               type);
        return simple(LUDO_TYPE_INVALID);
    }
    folded result = ludo_check_fold_constant(c, length, c->decl);
    if (!result.known) {
        /* Reported, here or at the constant, unless a constant is a later
           band's or is declared before the one it names. */
        const ludo_node_id named_one = names_pending(c, length);
        return named_one != 0 ? ludo_check_pending_with(c, length, named_one)
                              : simple(LUDO_TYPE_INVALID);
    }
    *value = result.bits;
    return type;
}

static ludo_type_id resolve_array(checker *c, ludo_node_id id) {
    ludo_node_id length = first(c, id);
    ludo_node_id element = next(c, length);
    uint64_t count = 0;
    if (element == 0) {
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id inner = ludo_check_stored(c, element, 0, ludo_check_resolve_type(c, element));
    ludo_type_id type = resolve_length(c, length, &count);
    if (soft(c, type) || soft(c, inner)) {
        return soft(c, type) ? type : inner;
    }
    return ludo_check_intern(c,
                             (ludo_type){.kind = LUDO_TYPE_ARRAY, .inner = inner, .length = count});
}

/* ch2 17.6: a struct of bytes: [N]u8 and len: usize, both defaulted. */
static ludo_type_id resolve_text_buffer(checker *c, ludo_node_id head, ludo_node_id args) {
    ludo_node_id length = first(c, args);
    uint64_t count = 0;
    if (length == 0 || next(c, length) != 0) {
        ludo_check_report(c, head, "bootstrap:check-arity", "this type takes one length", head);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = resolve_length(c, length, &count);
    if (soft(c, type)) {
        return type;
    }
    ludo_type_id bytes = ludo_check_intern(
        c, (ludo_type){.kind = LUDO_TYPE_ARRAY, .inner = simple(LUDO_TYPE_U8), .length = count});
    return ludo_check_intern(
        c, (ludo_type){.kind = LUDO_TYPE_TEXTBUF, .inner = bytes, .length = count});
}

ludo_type_id ludo_check_resolve_type(checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    ludo_type_id type;
    if (kind == LUDO_AST_NAMED_TYPE) {
        type = resolve_named(c, id);
    } else if (kind == LUDO_AST_ARRAY_TYPE) {
        type = resolve_array(c, id);
    } else if (kind == LUDO_AST_MEMBER && kind_of(c, first(c, id)) == LUDO_AST_ROOT) {
        type = resolve_blessed(c, id, id); /* ch1 9.8: a bracket argument is an expression shape */
    } else if (kind == LUDO_AST_MEMBER && kind_of(c, first(c, id)) == LUDO_AST_MEMBER &&
               is_root(c, first(c, first(c, id)))) {
        type = resolve_facade_type(c, id, first(c, id), id);
    } else if (kind == LUDO_AST_MEMBER && kind_of(c, first(c, id)) == LUDO_AST_IDENT) {
        type = resolve_qualified(c, id, first(c, id), id, false);
    } else if (kind == LUDO_AST_BRACKET && kind_of(c, first(c, id)) == LUDO_AST_MEMBER &&
               kind_of(c, first(c, first(c, id))) == LUDO_AST_IDENT) {
        type = resolve_qualified(c, id, first(c, first(c, id)), first(c, id), true);
    } else if (kind == LUDO_AST_BRACKET) {
        type = resolve_applied(c, first(c, id), next(c, first(c, id)));
    } else if (kind == LUDO_AST_OPTIONAL_TYPE || kind == LUDO_AST_VIEW_TYPE) {
        ludo_type_id inner = ludo_check_resolve_type(c, first(c, id));
        type =
            soft(c, inner)
                ? inner
                : ludo_check_wrap(
                      c, kind == LUDO_AST_VIEW_TYPE ? LUDO_TYPE_VIEW : LUDO_TYPE_OPTIONAL, inner);
    } else if (kind == LUDO_AST_MUTABLE_TYPE) {
        /* ch2 12.1: !T and T are the same type; the place records the mark, or
           the fn type whose parameter it is (ch2 7.1.1). */
        type = ludo_check_resolve_type(c, first(c, id));
    } else if (kind == LUDO_AST_FN_TYPE) {
        type = resolve_fn_type(c, id);
    } else if (kind == LUDO_AST_FALLIBLE_TYPE) {
        type = resolve_fallible(c, id);
    } else if (kind == LUDO_AST_IDENT) {
        type = resolve_head(c, id, id);
    } else if (kind == LUDO_AST_ERROR) {
        type = simple(LUDO_TYPE_INVALID);
    } else {
        type =
            ludo_check_pending(c, id, "a raw pointer"); /* raw pointers are the unsafe surface's */
    }
    c->facts[id].type = type;
    return type;
}
