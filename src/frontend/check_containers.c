/* What the language itself gives List and TextBuf: their methods, `List.from`
   and `format` (ch2 17.5, 17.6, ch3 11). */
#include "checker.h"

/* A mandated container's or buffer's method takes at most one value, and hands
   back nothing, an element or a failure to allocate. */
typedef enum method_part { PART_NONE, PART_COUNT, PART_ELEMENT, PART_BYTES, PART_FAILURE } part;

typedef struct method {
    const char *name;
    part takes;
    part returns;
    bool reads; /* it lends what the receiver holds, and changes nothing */
} method;

/* ch3 11.6, 11.7, 11.13. Each may change the list's structure, so each takes
   the receiver marked. */
static const method list_methods[] = {
    [LUDO_LIST_SWAP_REMOVE] = {"swap_remove", PART_COUNT, PART_ELEMENT, false},
    [LUDO_LIST_TRUNCATE] = {"truncate", PART_COUNT, PART_NONE, false},
    [LUDO_LIST_PUSH] = {"push", PART_ELEMENT, PART_FAILURE, false},
    [LUDO_LIST_RESERVE] = {"reserve", PART_COUNT, PART_FAILURE, false},
};

/* ch2 17.6, 17.6.1. */
static const method text_methods[] = {
    [LUDO_TEXT_APPEND] = {"append", PART_BYTES, PART_NONE, false},
    [LUDO_TEXT_CLEAR] = {"clear", PART_NONE, PART_NONE, false},
    [LUDO_TEXT_VIEW] = {"view", PART_NONE, PART_BYTES, true},
};

/* ch3 11.13.5, 11.13.8: names a reader expects and the spec declines. */
static const char *const declined_methods[] = {"clear", "retain", "swap", "with_capacity"};

static ludo_type_id method_part_type(checker *c, part which, ludo_type_id receiver) {
    if (which == PART_ELEMENT) {
        return type_at(c, receiver)->inner;
    }
    if (which == PART_FAILURE) {
        return ludo_check_signature_type_of(
            c, (ludo_signature_type){LUDO_TYPE_FALLIBLE, LUDO_FACADE_OUT_OF_MEMORY});
    }
    return which == PART_BYTES   ? ludo_check_wrap(c, LUDO_TYPE_VIEW, simple(LUDO_TYPE_U8))
           : which == PART_COUNT ? simple(LUDO_TYPE_USIZE)
                                 : simple(LUDO_TYPE_UNIT);
}

static ludo_type_id check_mandated_method(checker *c, ludo_node_id id, const method *methods,
                                          size_t count, ludo_ref_kind ref, arguments args) {
    ludo_node_id callee = first(c, id);
    ludo_type_id type = c->facts[args.receiver].type;
    for (size_t i = 0; i < count; i++) {
        if (!named(c, callee, methods[i].name)) {
            continue;
        }
        bool marked = false;
        ludo_node_id root = ludo_check_place_root(c, args.receiver, &marked);
        if (methods[i].reads) {
            c->facts[id].ref = LUDO_REF_UFCS; /* ch3 6.5: its view derives from the receiver */
        } else if (!marked) {
            ludo_check_report(c, args.receiver, "bootstrap:check-unmarked-mutation",
                              "this method changes its receiver: write the mark after the root",
                              root);
        }
        ludo_type_id params[] = {method_part_type(c, methods[i].takes, type)};
        ludo_type fn = {.kind = LUDO_TYPE_FN,
                        .inner = method_part_type(c, methods[i].returns, type),
                        .params = params,
                        .param_count = methods[i].takes == PART_NONE ? 0u : 1u};
        c->facts[callee].ref = ref;
        c->facts[callee].index = (uint32_t)i;
        const local *entry =
            ludo_check_move_only(c, type) && root != 0 ? ludo_check_lookup_local(c, root) : NULL;
        ludo_check_lent(c, id, entry);
        ludo_node_id def = entry != NULL ? entry->def : 0;
        size_t since = c->event_count;
        ludo_type_id result =
            ludo_check_args(c, id, (arguments){.rest = args.rest}, (callable){.fn = &fn});
        if (def != 0) {
            /* A list inside a container is a place there, which an argument
               may have replaced. */
            bool inside = kind_of(c, first(c, args.receiver)) != LUDO_AST_IDENT;
            (void)ludo_check_handed(c, args.receiver, (origins){&def, 1, false}, since,
                                    c->event_count, inside, true);
            ludo_check_record(c, EVENT_LEND, def, root);
        }
        return result;
    }
    return ludo_check_pending_named(
        c, id, "the method ",
        words_of(c, callee)); /* items, insert, format, ...: not in the program */
}

/* value.name(...), where the value is a List. */
ludo_type_id ludo_check_list_method(checker *c, ludo_node_id id, arguments args) {
    ludo_node_id callee = first(c, id);
    for (size_t i = 0; i < sizeof declined_methods / sizeof declined_methods[0]; i++) {
        if (named(c, callee, declined_methods[i])) {
            ludo_check_report(
                c, callee, "bootstrap:check-no-such-method",
                "List has no such method: cull with `swap_remove`, empty with `truncate(0)`",
                callee);
            return simple(LUDO_TYPE_INVALID);
        }
    }
    return check_mandated_method(c, id, list_methods, sizeof list_methods / sizeof list_methods[0],
                                 LUDO_REF_LIST_METHOD, args);
}

/* The same, where it is a TextBuf. */
ludo_type_id ludo_check_text_method(checker *c, ludo_node_id id, arguments args) {
    return check_mandated_method(c, id, text_methods, sizeof text_methods / sizeof text_methods[0],
                                 LUDO_REF_TEXT_METHOD, args);
}

/* ch2 17.5: the literal's holes, `{}` and nothing else. */
static bool count_holes(checker *c, ludo_node_id literal, size_t *holes) {
    size_t length = 0;
    const char *source = text_of(c, literal, &length);
    uint8_t *text = ludo_arena_alloc(c->arena, length + 1);
    if (text == NULL) {
        c->exhausted = true;
        return false;
    }
    size_t used = ludo_literal_string(source, length, text);
    *holes = 0;
    for (size_t i = 0; ludo_format_hole(text, used, &i); i += 2) {
        ++*holes;
    }
    return true;
}

bool ludo_format_hole(const uint8_t *text, size_t length, size_t *at_byte) {
    for (; *at_byte + 1 < length; ++*at_byte) {
        if (text[*at_byte] == '{' && text[*at_byte + 1] == '}') {
            return true;
        }
    }
    return false;
}

/* format(dst!, "...", ...) (ch2 17.5). It is no value, so it is typed here. */
ludo_type_id ludo_check_format(checker *c, ludo_node_id id, ludo_node_id dst) {
    ludo_node_id callee = first(c, id);
    ludo_node_id text = dst != 0 ? next(c, dst) : 0;
    ludo_type_id bytes = ludo_check_wrap(c, LUDO_TYPE_VIEW, simple(LUDO_TYPE_U8));
    if (text == 0) {
        ludo_check_report(c, id, "bootstrap:check-arity",
                          "`format` takes a buffer and a format string", callee);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id got = ludo_check_expr(c, dst, bytes);
    if (!ludo_check_assignable(c, got, bytes)) {
        ludo_check_report(c, dst, "bootstrap:check-mismatch", "this argument has the wrong type",
                          dst);
    } else {
        ludo_check_pass_argument(c, dst, bytes, true, true);
    }
    size_t holes = 0;
    if (kind_of(c, text) != LUDO_AST_LITERAL || token_kind(c, text) != LUDO_TOK_STRING) {
        ludo_check_report(c, text, "bootstrap:check-format",
                          "the format string is a literal, so its holes are checked here", text);
        return bytes;
    }
    (void)ludo_check_expr(c, text, 0);
    if (!count_holes(c, text, &holes)) {
        return bytes;
    }
    size_t values = 0;
    size_t *ends = ludo_arena_alloc(c->arena, child_count(c, id) * sizeof *ends);
    if (ends == NULL) {
        c->exhausted = true;
        return bytes;
    }
    ends[0] = c->event_count;
    for (ludo_node_id it = next(c, text); it != 0; it = next(c, it), values++) {
        ludo_type_id type = ludo_check_expr(c, it, 0);
        ends[values + 1] = c->event_count;
        ludo_type_kind kind = tkind(c, type);
        if (!soft(c, type) && !is_numeric(c, type) && kind != LUDO_TYPE_BOOL &&
            kind != LUDO_TYPE_CHAR && kind != LUDO_TYPE_STRING &&
            !(has_elements(c, type) && type_at(c, type)->inner == simple(LUDO_TYPE_U8))) {
            ludo_check_report_type(c, it, "bootstrap:check-format",
                                   "a hole takes an integer, a float, a bool, a char or text",
                                   type);
        }
    }
    ludo_check_view_kept(c, dst, ends[0]);
    size_t k = 1;
    for (ludo_node_id it = next(c, text); it != 0; it = next(c, it), k++) {
        ludo_check_view_kept(c, it, ends[k]);
    }
    if (holes != values) {
        ludo_check_report(
            c, id, "bootstrap:check-format",
            "the format string has a different number of `{}` holes from the values given", callee);
    }
    c->facts[callee].ref = LUDO_REF_FORMAT;
    return bytes;
}

/* The prelude's List, unless a nearer name is one. */
bool ludo_check_names_list(checker *c, ludo_node_id id) {
    return kind_of(c, id) == LUDO_AST_IDENT && named(c, id, "List") &&
           ludo_check_lookup_local(c, id) == NULL && ludo_check_lookup_decl(c, id) == 0 &&
           ludo_check_lookup_binding(c, id) == NULL;
}

/* The fields between a persist and a node of its initialiser: `.bag.items`.
   False when the node is not under id. */
static bool literal_path(const checker *c, ludo_node_id id, ludo_node_id target, spelling *out) {
    size_t before = out->length;
    if (kind_of(c, id) == LUDO_AST_NAMED_ITEM) {
        size_t count = 0;
        const char *text = text_of(c, id, &count);
        ludo_check_append(out, ".", 1);
        ludo_check_append(out, text, count);
    }
    if (id == target) {
        return true;
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (literal_path(c, it, target, out)) {
            return true;
        }
    }
    out->length = before;
    return false;
}

/* What List.from allocates from (ch3 9.12, ch5 4.5.7), or the type that says
   why it cannot. */
static ludo_type_id check_list_allocator(checker *c, ludo_node_id id, ludo_node_id allocator) {
    const bool was_pending = c->pending;
    const size_t waiting = c->waiting_count;
    ludo_type_id from = ludo_check_expr(c, allocator, 0);
    if (tkind(c, from) == LUDO_TYPE_INVALID) {
        return from;
    }
    if (c->persist == 0) {
        if (soft(c, from)) {
            return from; /* an Allocator of the program's own */
        }
        if (!is_facade(c, from, LUDO_FACADE_SCRATCH)) {
            ludo_check_report_type(c, allocator, "bootstrap:check-mismatch",
                                   "`List.from` allocates from an allocator", from);
            return simple(LUDO_TYPE_INVALID);
        }
        ludo_check_pass_argument(c, allocator, from, true, false); /* ch3 9.9 */
        return from;
    }
    if (c->facts[allocator].ref == LUDO_REF_HEAP) {
        c->pending = was_pending; /* heap is read here, whatever its type is */
        c->waiting_count = waiting;
        return simple(LUDO_TYPE_UNIT);
    }
    if (soft(c, from)) {
        return from;
    }
    /* ch3 9.10, ch5 4.5.7: the code behind it is the reloadable image's. */
    spelling path = {0};
    words name = words_of(c, c->persist);
    ludo_check_append(&path, name.text, name.length);
    (void)literal_path(c, c->persist, id, &path);
    ludo_check_report_text(c, allocator, "bootstrap:check-persist-allocator",
                           "a `persist` container is backed by `heap`, not by an allocator of the "
                           "program's own",
                           spelled(&path), name);
    return simple(LUDO_TYPE_INVALID);
}

/* List.from(allocator, { ... }). In a `persist` initialiser it yields the List
   itself, because a failed allocation there is a fault (ch3 11.10, ch5 4.6.1);
   anywhere else it is fallible (ch3 11.6). */
ludo_type_id ludo_check_list_from(checker *c, ludo_node_id id, ludo_node_id callee,
                                  ludo_type_id expected) {
    ludo_node_id allocator = next(c, callee);
    ludo_node_id made = allocator != 0 ? next(c, allocator) : 0;
    if (made == 0 || next(c, made) != 0) {
        ludo_check_report(c, id, "bootstrap:check-arity",
                          "`List.from` takes an allocator and the first elements", callee);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id from = check_list_allocator(c, id, allocator);
    if (soft(c, from)) {
        return from;
    }
    c->facts[callee].ref = LUDO_REF_LIST_FROM;
    if (expected == 0 || tkind(c, expected) != LUDO_TYPE_LIST ||
        kind_of(c, made) != LUDO_AST_AGGREGATE || (at(c, made)->flags & LUDO_AST_PREFIXED) != 0) {
        return expected != 0 && soft(c, expected) ? expected
               : expected == 0 || tkind(c, expected) != LUDO_TYPE_LIST
                   ? ludo_check_pending(c, id, "`List.from` where no `List` type is written")
                   : ludo_check_pending(c, made, "`List.from` of what is no plain `{ }` literal");
    }
    ludo_type_id element = type_at(c, expected)->inner;
    for (ludo_node_id item = first(c, made); item != 0; item = next(c, item)) {
        ludo_ast_kind kind = kind_of(c, item);
        if (kind == LUDO_AST_ERROR) {
            return simple(LUDO_TYPE_INVALID);
        }
        if (kind == LUDO_AST_NAMED_ITEM || kind == LUDO_AST_KEYED_ITEM) {
            ludo_check_report_type(c, item, "bootstrap:check-literal-item",
                                   "a List's first elements are bare items, one each", expected);
            return simple(LUDO_TYPE_INVALID);
        }
        ludo_check_item(c, item, element);
    }
    c->facts[made].type = expected;
    if (c->persist != 0) {
        return expected;
    }
    ludo_type_id error = ludo_check_facade_type(c, LUDO_FACADE_OUT_OF_MEMORY);
    return ludo_check_intern(
        c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE, .inner = expected, .error = error});
}
