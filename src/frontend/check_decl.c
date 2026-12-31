/* One declaration at a time: signatures and bodies, types and their alignment,
   assets, `persist`, the frame and the entry file's top level. */
#include "checker.h"

/* A value parameter's annotation is `usize` (ch2 5.7), as TextBuf[N] has. */
static bool value_parameter(const checker *c, ludo_node_id param) {
    ludo_node_id constraint = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS));
    return constraint != 0 && named(c, first(c, constraint), "usize");
}

/* Each type parameter is opaque (ch2 5.2), and its constraints are resolved
   against the parameters already in scope. */
void ludo_check_generic_params(checker *c, ludo_node_id generics) {
    c->generics = generics;
    for (ludo_node_id it = first(c, generics); it != 0; it = next(c, it)) {
        c->facts[it].type =
            value_parameter(c, it)
                ? ludo_check_pending_named(c, it, "the value parameter ", words_of(c, it))
                : ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_PARAM, .decl = it});
    }
    for (ludo_node_id it = first(c, generics); it != 0; it = next(c, it)) {
        if (value_parameter(c, it)) {
            continue;
        }
        for (ludo_node_id k = first(c, child_of_kind(c, it, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            (void)ludo_check_resolve_constraint(c, k);
        }
    }
}

static void check_fn_signature(checker *c, ludo_node_id id) {
    ludo_check_generic_params(c, child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS));
    ludo_check_signature(c, id);
}

/* A signature's result: one type, or the group `-> A, B` returns (ch3 14). */
static ludo_type_id resolve_returns(checker *c, ludo_node_id returns, bool receiver) {
    ludo_type_id parts[16];
    size_t count = 0;
    ludo_type_id unsettled = 0;
    for (ludo_node_id it = first(c, returns); it != 0; it = next(c, it)) {
        if (count == sizeof parts / sizeof parts[0]) {
            return ludo_check_pending(c, it, "a function that returns more than 16 values");
        }
        ludo_type_id type = ludo_check_resolve_type(c, it);
        if (ludo_check_carries_view(c, type) && kind_of(c, it) == LUDO_AST_MUTABLE_TYPE) {
            /* ch3 6.8 */
            ludo_check_report(
                c, it, "bootstrap:check-view-return",
                "a returned view is writable when the caller marks the receiver, so drop the !", 0);
            type = simple(LUDO_TYPE_INVALID);
        } else if (ludo_check_carries_view(c, type) && !receiver) {
            ludo_check_report(c, it, "bootstrap:check-view-return",
                              "a function with no receiver to derive from cannot return a view", 0);
            type = simple(LUDO_TYPE_INVALID);
        }
        unsettled = soft(c, type) ? type : unsettled;
        parts[count++] = type;
    }
    if (unsettled != 0 || count == 1) {
        return unsettled != 0 ? unsettled : parts[0];
    }
    for (size_t i = 0; i < count; i++) {
        if (tkind(c, parts[i]) == LUDO_TYPE_FALLIBLE) {
            return ludo_check_pending(
                c, returns, "several results beside `rescue`"); /* a group is never the error
                                                                   channel (ch3 14.4) */
        }
    }
    return ludo_check_intern(
        c, (ludo_type){.kind = LUDO_TYPE_GROUP, .params = parts, .param_count = count});
}

/* The FN type of a declaration or an interface member, against the generics
   in scope. */
void ludo_check_signature(checker *c, ludo_node_id id) {
    ludo_type_id params[16];
    uint32_t marks = 0;
    size_t count = 0;
    for (ludo_node_id it = first(c, child_of_kind(c, id, LUDO_AST_PARAMS)); it != 0;
         it = next(c, it)) {
        if (count == sizeof params / sizeof params[0]) {
            c->facts[id].type =
                ludo_check_pending(c, it, "a function with more than 16 parameters");
            return;
        }
        ludo_type_id type = ludo_check_resolve_type(c, first(c, it));
        c->facts[it].type = type;
        marks |= ludo_check_marked_parameter(c, it) ? 1u << count : 0u;
        params[count++] = type;
    }
    ludo_node_id returns = child_of_kind(c, id, LUDO_AST_RETURNS);
    ludo_type_id result =
        returns != 0 ? resolve_returns(c, returns, count != 0) : simple(LUDO_TYPE_UNIT);
    c->facts[id].type = ludo_check_intern(c, (ludo_type){.kind = LUDO_TYPE_FN,
                                                         .inner = result,
                                                         .params = params,
                                                         .param_count = count,
                                                         .marks = marks});
}

static void begin_body(checker *c) {
    c->local_count = 0;
    c->event_count = 0;
    c->take_count = 0;
    c->exit_count = 0;
    c->lent_count = 0;
    c->turn = (loop){0};
}

/* ch1 6.7.2. Where the last statement ran on into the line that was to be the
   function's value, and that is reported, no value is missing. */
static void report_missing_return(checker *c, ludo_node_id id, ludo_node_id last) {
    ludo_ast_kind kind = kind_of(c, last);
    bool simple_statement = kind == LUDO_AST_LET || kind == LUDO_AST_ASSIGN ||
                            kind == LUDO_AST_COMPOUND_ASSIGN || kind == LUDO_AST_EXPR_STMT ||
                            kind == LUDO_AST_MODIFIER;
    if (simple_statement && c->joined != 0 &&
        at(c, c->joined)->span.offset >= at(c, last)->span.offset &&
        at(c, c->joined)->span.file == at(c, last)->span.file) {
        return;
    }
    ludo_check_report(c, id, "bootstrap:check-missing-return",
                      "this function can reach its end without returning a value", id);
    ludo_span second = {0};
    if (simple_statement && ludo_check_find_joined(c, last, SIZE_MAX, &second) != 0) {
        ludo_check_also_at(c, second, JOINED_NOTE);
    }
}

static void check_fn_body(checker *c, ludo_node_id id) {
    ludo_node_id block = child_of_kind(c, id, LUDO_AST_BLOCK);
    c->generics = child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS);
    c->result = type_at(c, c->facts[id].type)->kind == LUDO_TYPE_FN
                    ? type_at(c, c->facts[id].type)->inner
                    : simple(LUDO_TYPE_PENDING);
    begin_body(c);
    c->receiver = first(c, child_of_kind(c, id, LUDO_AST_PARAMS));
    for (ludo_node_id it = c->receiver; it != 0; it = next(c, it)) {
        ludo_check_bind(c, it, c->facts[it].type, kind_of(c, first(c, it)) == LUDO_AST_MUTABLE_TYPE,
                        true);
    }
    ludo_check_block(c, block);
    ludo_node_id last = 0;
    for (ludo_node_id it = first(c, block); it != 0; it = next(c, it)) {
        last = it;
    }
    if (tkind(c, c->result) != LUDO_TYPE_UNIT && !soft(c, c->result) &&
        kind_of(c, last) != LUDO_AST_TAIL && !(last != 0 && ludo_check_diverges(c, last))) {
        report_missing_return(c, id, last);
    }
    c->local_count = 0;
}

/* The type's own #align included, which only raises it. ch3 8.2, 8.5: C's rule for a struct, the
   widest variant and the tag for a sum type. Where the spec fixes no representation the two bounds
   differ. */
static alignment align_of(checker *c, ludo_type_id id) {
    static const uint8_t fixed[] = {
        [LUDO_TYPE_UNIT] = 1, [LUDO_TYPE_BOOL] = 1, [LUDO_TYPE_I8] = 1,    [LUDO_TYPE_I16] = 2,
        [LUDO_TYPE_I32] = 4,  [LUDO_TYPE_I64] = 8,  [LUDO_TYPE_U8] = 1,    [LUDO_TYPE_U16] = 2,
        [LUDO_TYPE_U32] = 4,  [LUDO_TYPE_U64] = 8,  [LUDO_TYPE_F32] = 4,   [LUDO_TYPE_F64] = 8,
        [LUDO_TYPE_CHAR] = 4, [LUDO_TYPE_VEC2] = 4, [LUDO_TYPE_IVEC2] = 4,
    };
    alignment most = {1, 1};
    const ludo_type *t = type_at(c, id);
    while (t->kind == LUDO_TYPE_ARRAY || t->kind == LUDO_TYPE_OPTIONAL ||
           t->kind == LUDO_TYPE_DISTINCT) {
        t = type_at(c, t->inner); /* an optional's tag is one byte */
    }
    if (t->kind < sizeof fixed / sizeof fixed[0] && fixed[t->kind] != 0) {
        return (alignment){fixed[t->kind], fixed[t->kind]};
    }
    if (t->kind != LUDO_TYPE_STRUCT && t->kind != LUDO_TYPE_ENUM) {
        /* usize is an address wide (ch1 2.4), and TextBuf holds one; the
           others have no fixed form. */
        return t->kind == LUDO_TYPE_USIZE || t->kind == LUDO_TYPE_TEXTBUF ? (alignment){4, 8}
                                                                          : (alignment){1, 16};
    }
    struct settled *known = &c->settled[t->decl];
    if (known->align_state != UNKNOWN) {
        return known->align_state == KNOWN ? known->align : most;
    }
    known->align_state = WORKING;
    ludo_node_id body = at(c, t->decl)->last_child;
    if (kind_of(c, body) == LUDO_AST_ENUM) {
        size_t variants = child_count(c, body);
        most.low = variants <= 256 ? 1 : variants <= 65536 ? 2 : 4;
        most.high = most.low;
    }
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        bool field = kind_of(c, body) == LUDO_AST_STRUCT;
        for (ludo_node_id it = field ? part : first(c, part); it != 0;
             it = field ? 0 : next(c, it)) {
            alignment one = align_of(c, c->facts[it].type);
            most.low = one.low > most.low ? one.low : most.low;
            most.high = one.high > most.high ? one.high : most.high;
        }
    }
    for (ludo_node_id it = first(c, t->decl); kind_of(c, it) == LUDO_AST_ATTRIBUTE;
         it = next(c, it)) {
        ludo_node_id value = first(c, it);
        uint64_t bits = 0;
        if (kind_of(c, value) == LUDO_AST_IDENT) {
            bits = c->constants[ludo_check_lookup_decl(c, value)].bits;
        } else if (kind_of(c, value) == LUDO_AST_MEMBER) {
            bits = c->constants[ludo_check_find_qualified(c, first(c, value), value)].bits;
        } else if (kind_of(c, value) == LUDO_AST_LITERAL) {
            (void)ludo_check_literal_value(c, value, &bits);
        }
        if (named(c, it, "align") && bits > most.low) {
            most.low = bits;
            most.high = bits > most.high ? bits : most.high;
        }
    }
    known->align = most;
    known->align_state = KNOWN;
    return most;
}

/* ch3 8.3.1: the error names the type and the value. */
static void check_align(checker *c, ludo_node_id decl) {
    for (ludo_node_id it = first(c, decl); kind_of(c, it) == LUDO_AST_ATTRIBUTE; it = next(c, it)) {
        ludo_node_id value = first(c, it);
        if (!named(c, it, "align")) {
            continue; /* reported by check_attributes */
        }
        if (value == 0 || next(c, value) != 0) {
            ludo_check_report(c, it, "bootstrap:check-align", "#align takes one constant", decl);
            continue;
        }
        ludo_type_id type = ludo_check_constant(c, value, simple(LUDO_TYPE_USIZE));
        folded n = {0};
        if (soft(c, type)) {
            continue;
        }
        if (is_integer(c, type) && ludo_check_foldable(c, value)) {
            n = ludo_check_fold_constant(c, value, decl);
        }
        if (!n.known || n.bits == 0 || (n.bits & (n.bits - 1)) != 0) {
            ludo_check_report_text(c, it, "bootstrap:check-align",
                                   "#align takes a constant power of two", words_of(c, value),
                                   words_of(c, decl));
            continue;
        }
        c->facts[decl].index = n.bits < UINT32_MAX ? (uint32_t)n.bits : UINT32_MAX;
        alignment natural = align_of(c, c->facts[decl].type);
        if (n.bits < natural.low) {
            ludo_check_report_text(c, it, "bootstrap:check-align",
                                   "#align cannot lower the type's natural alignment",
                                   words_of(c, value), words_of(c, decl));
        } else if (n.bits < natural.high) {
            (void)ludo_check_pending(
                c, it,
                "`#align` on a type whose layout is still open"); /* a field whose representation no
                                                                     clause fixes */
        }
    }
}

void ludo_check_type_decl(checker *c, ludo_node_id id, pass which) {
    ludo_node_id body = 0;
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        body = it;
    }
    ludo_ast_kind kind = kind_of(c, body);
    if (child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS) != 0 ||
        (kind != LUDO_AST_STRUCT && kind != LUDO_AST_ENUM && kind != LUDO_AST_DISTINCT)) {
        (void)ludo_check_pending_named(c, id,
                                       kind == LUDO_AST_STRUCT || kind == LUDO_AST_ENUM ||
                                               kind == LUDO_AST_DISTINCT
                                           ? "the generic type "
                                           : "the type alias ",
                                       words_of(c, id));
        return;
    }
    if (which == PASS_BODIES) {
        check_align(c, id);
    }
    if (which == PASS_DISTINCTS && kind == LUDO_AST_DISTINCT) {
        (void)ludo_check_resolve_type(c, first(c, body));
        return;
    }
    if (which == PASS_TYPES && kind == LUDO_AST_ENUM) {
        for (ludo_node_id variant = first(c, body); variant != 0; variant = next(c, variant)) {
            for (ludo_node_id payload = first(c, variant); payload != 0;
                 payload = next(c, payload)) {
                /* ch3 6.3: a payload is stored as a field is. */
                c->facts[payload].type =
                    ludo_check_stored(c, payload, variant, ludo_check_resolve_type(c, payload));
            }
        }
        return;
    }
    if (kind != LUDO_AST_STRUCT || which == PASS_DISTINCTS) {
        return;
    }
    for (ludo_node_id field = first(c, body); field != 0; field = next(c, field)) {
        if (which == PASS_TYPES) {
            c->facts[field].type =
                ludo_check_stored(c, field, field, ludo_check_resolve_type(c, first(c, field)));
            continue;
        }
        ludo_node_id fallback = next(c, first(c, field));
        if (fallback != 0 && c->facts[fallback].type == 0) {
            ludo_check_default(c, field, fallback); /* unless a constant took it */
        }
    }
}

/* An asset may be declared in any module, and its content is its library's own
   (ch5 8.1, 8.2, ch4 3.6). A storage slot has a name and no path (ch6 8.1,
   8.2), and is the entry file's (ch6 8.2.1): it is state, as a persist is. */
static void check_extern_source(checker *c, ludo_node_id id, ludo_node_id path, bool storage) {
    const ludo_module *module = ludo_program_module(c->program, id);
    if (storage && path != 0) {
        ludo_check_report(c, path, "bootstrap:check-extern-path",
                          "a storage slot has a name and no path", id);
    } else if (!storage && path == 0) {
        ludo_check_report(c, id, "bootstrap:check-extern-path",
                          "an asset names the file its bytes are in", id);
    } else if (storage && !in_entry(c, id)) {
        ludo_check_report(
            c, id, "bootstrap:check-module-storage",
            "a storage slot outlives the program, so only the entry file declares one", id);
    } else if (path != 0 &&
               ludo_asset_crosses_library(c->session, module->file, id - module->base)) {
        ludo_check_report(c, path, "bootstrap:check-library-boundary",
                          "an asset's path stays inside its library, which carries its own content",
                          id);
    }
}

/* A tool works in one folder, which the person who starts it names, and the entry file declares
   (ch6 8.19). */
static void check_extern_folder(checker *c, ludo_node_id id, ludo_node_id path) {
    if (path != 0) {
        ludo_check_report(c, path, "bootstrap:check-extern-path",
                          "a folder has a name and no path: whoever starts the tool says which",
                          id);
    } else if (!in_entry(c, id)) {
        ludo_check_report(c, id, "bootstrap:check-module-folder",
                          "only the entry file declares a folder: take it as a parameter", id);
    } else if (c->folder != 0) {
        ludo_check_report(c, id, "bootstrap:check-second-folder",
                          "a tool works in one folder, and declares it once", id);
        ludo_check_also(c, c->folder, "it is declared here");
    } else {
        c->folder = id;
    }
}

/* ch1 5.14: the classes are image, font, shader, storage and folder. */
static void check_extern_item(checker *c, ludo_node_id id) {
    static const struct {
        const char *name;
        ludo_extern_class class_id;
    } classes[] = {{"image", LUDO_EXTERN_IMAGE},
                   {"font", LUDO_EXTERN_FONT},
                   {"shader", LUDO_EXTERN_SHADER},
                   {"storage", LUDO_EXTERN_STORAGE},
                   {"folder", LUDO_EXTERN_FOLDER}};
    ludo_node_id class_name = first(c, id);
    ludo_node_id path = next(c, class_name);
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        if (named(c, class_name, classes[i].name)) {
            if (classes[i].class_id == LUDO_EXTERN_FOLDER) {
                check_extern_folder(c, id, path);
            } else {
                check_extern_source(c, id, path, classes[i].class_id == LUDO_EXTERN_STORAGE);
            }
            c->facts[id].type = ludo_check_intern(
                c, (ludo_type){.kind = LUDO_TYPE_EXTERN, .extern_class = classes[i].class_id});
            return;
        }
    }
    ludo_check_report(c, class_name, "bootstrap:check-extern-class",
                      "an extern item is an image, font, shader, storage or folder", class_name);
    c->facts[id].type = simple(LUDO_TYPE_INVALID);
}

/* ch1 12.2: the set is closed, and each name marks one kind of declaration. */
static void check_attributes(checker *c, ludo_node_id id) {
    bool is_type = kind_of(c, id) == LUDO_AST_TYPE_DECL;
    if (!is_type && kind_of(c, id) != LUDO_AST_FN) {
        return; /* reported by the parser */
    }
    for (ludo_node_id it = first(c, id); kind_of(c, it) == LUDO_AST_ATTRIBUTE; it = next(c, it)) {
        if (is_type ? !named(c, it, "align")
                    : !named(c, it, "vertex") && !named(c, it, "fragment")) {
            ludo_check_report(c, it, "bootstrap:check-unknown-attribute",
                              "no attribute of this name marks this declaration", it);
        }
    }
}

/* ch5 4.2-4.6. From here to the end of the top level, and in the frame, the
   name is a local that is never rebound without its mark, and whose value is
   the declaration's own cell. */
static void check_persist(checker *c, ludo_node_id id) {
    ludo_node_id type_node = first(c, id);
    ludo_node_id init = type_node != 0 ? next(c, type_node) : 0;
    ludo_type_id type = ludo_check_held(c, type_node, id, ludo_check_resolve_type(c, type_node));
    spelling path = {0};
    if (ludo_check_holds(c, id, type, LUDO_TYPE_FN, &path)) {
        ludo_check_report_text(
            c, type_node, "bootstrap:check-persist-function",
            "a `persist` holds no function: a reload replaces the code it points at",
            spelled(&path), words_of(c, id));
        type = simple(LUDO_TYPE_INVALID); /* ch5 4.5.3 */
    }
    type = ludo_check_stored(c, type_node, id, type); /* ch3 6.3 */
    if (init == 0) {
        ludo_check_report(c, id, "bootstrap:check-persist-initialiser",
                          "a `persist` declaration carries an initialiser", id); /* ch5 4.3.1 */
    } else if (tkind(c, type) != LUDO_TYPE_INVALID) {
        c->persist = id;
        ludo_type_id got = ludo_check_expr(c, init, type);
        if (!ludo_check_assignable(c, got, type)) {
            ludo_check_report(c, init, "bootstrap:check-mismatch",
                              "the initialiser does not have the annotated type", id);
        }
        ludo_check_consume(c, init, type, false);
        c->persist = 0;
    }
    ludo_check_bind(c, id, type, kind_of(c, type_node) == LUDO_AST_MUTABLE_TYPE, true);
    if (c->local_count != 0) {
        c->locals[c->local_count - 1].persistent = true;
    }
    c->facts[id].ref = LUDO_REF_NONE; /* a declaration, not a slot of a frame */
}

/* ch5 3.4: exactly `screen: !Target, scratch: !Scratch`, names included. */
static void check_frame_parameters(checker *c, ludo_node_id id) {
    static const char *const names[] = {"screen", "scratch"};
    const ludo_type_id types[] = {simple(LUDO_TYPE_TARGET),
                                  ludo_check_facade_type(c, LUDO_FACADE_SCRATCH)};
    ludo_node_id params = child_of_kind(c, id, LUDO_AST_PARAMS);
    ludo_node_id wrong = 0;
    size_t count = 0;
    for (ludo_node_id it = first(c, params); it != 0; it = next(c, it), count++) {
        c->facts[it].type = ludo_check_resolve_type(c, first(c, it));
        bool right =
            count < 2 && named(c, it, names[count]) && ludo_check_marked_parameter(c, it) &&
            (c->facts[it].type == types[count] || tkind(c, c->facts[it].type) == LUDO_TYPE_INVALID);
        wrong = wrong == 0 && !right ? it : wrong;
    }
    if (wrong != 0 || count != 2) {
        ludo_check_report(c, wrong != 0 ? wrong : id, "bootstrap:check-frame-parameters",
                          "the frame entry takes exactly `screen: !Target, scratch: !Scratch`",
                          wrong);
    }
}

/* ch5 3: the frame entry, with what the top level left in scope. It runs again
   and again, so its body is a loop's to the deaths in it, and to nothing else:
   a `break` has no loop here. */
static void check_frame(checker *c, ludo_node_id id) {
    c->decl = id;
    c->pending = false;
    for (size_t i = 0; i < c->local_count; i++) {
        c->locals[i].constant = !c->locals[i].persistent; /* ch5 2.6 */
    }
    check_frame_parameters(c, id);
    loop enclosing = ludo_check_enter_loop(c);
    size_t depth = c->loop_depth;
    c->loop_depth = 0;
    for (ludo_node_id it = first(c, child_of_kind(c, id, LUDO_AST_PARAMS)); it != 0;
         it = next(c, it)) {
        ludo_check_bind(c, it, c->facts[it].type, ludo_check_marked_parameter(c, it), true);
    }
    ludo_check_block(c, child_of_kind(c, id, LUDO_AST_BLOCK));
    c->loop_depth = depth;
    ludo_check_leave_loop(c, enclosing);
    c->facts[id].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
}

/* ch5 3.2: at most one. */
static void check_one_frame(checker *c, ludo_node_id id) {
    if (c->frame == 0) {
        c->frame = id;
        return;
    }
    c->decl = id;
    ludo_check_report(c, id, "bootstrap:check-duplicate", "a program declares one frame entry", 0);
    ludo_check_also(c, c->frame, "it is declared here");
}

/* ch5 2.2: the entry file's top level is one body, read in source order. */
void ludo_check_top_level(checker *c) {
    const ludo_module *entry = &c->program->modules[c->program->module_count - 1];
    begin_body(c);
    c->top_level = true;
    c->result = simple(LUDO_TYPE_UNIT);
    c->receiver = 0;
    c->generics = 0;
    for (ludo_node_id it = first(c, entry->base + entry->file->ast.root); it != 0 && !c->exhausted;
         it = next(c, it)) {
        bool persist = kind_of(c, it) == LUDO_AST_PERSIST;
        if (kind_of(c, it) == LUDO_AST_FRAME) {
            check_one_frame(c, it);
        }
        if (!persist && !ludo_check_is_statement(kind_of(c, it))) {
            continue;
        }
        c->decl = it;
        c->pending = false;
        if (persist) {
            check_persist(c, it);
        } else {
            c->statement = it;
            ludo_check_statement(c, it);
            c->statement = 0;
        }
        c->facts[it].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
    }
    c->top_level = false;
    if (c->frame != 0 && !c->exhausted) {
        check_frame(c, c->frame);
    }
    c->local_count = 0;
}

/* ch5 2.3, 4.2.1: what runs, and what lasts, is the entry file's. */
static void check_imported_item(checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_FRAME) {
        ludo_check_report(c, id, "bootstrap:check-module-frame",
                          "only the entry file declares the frame entry", 0); /* ch5 3.3 */
        return;
    }
    if (kind_of(c, id) == LUDO_AST_PERSIST) {
        ludo_check_report(c, id, "bootstrap:check-module-persist",
                          "only the entry file declares a `persist`: take the state as a parameter",
                          id);
        return;
    }
    words name = ludo_check_module_name(c, ludo_program_module(c->program, id));
    ludo_check_report_text(c, id, "bootstrap:check-module-statement",
                           "a module that is used never runs, so it holds no statement", name,
                           name);
}

void ludo_check_decl(checker *c, ludo_node_id id, pass which) {
    ludo_ast_kind kind = kind_of(c, id);
    c->decl = id;
    if (kind == LUDO_AST_PERSIST || kind == LUDO_AST_FRAME || ludo_check_is_statement(kind)) {
        /* The entry file's are one body (ludo_check_top_level). */
        if (which == PASS_BODIES && !in_entry(c, id)) {
            check_imported_item(c, id);
        }
        c->facts[id].state = LUDO_CHECK_CHECKED;
        return;
    }
    if (kind == LUDO_AST_ERROR || kind == LUDO_AST_EXPLICIT || kind == LUDO_AST_LIBRARY ||
        kind == LUDO_AST_ATTRIBUTE || kind == LUDO_AST_USE) {
        c->facts[id].state = LUDO_CHECK_NOT_A_DECLARATION;
        return;
    }
    ludo_node_id body = at(c, id)->last_child;
    if (which == PASS_TYPES) {
        check_attributes(c, id);
    }
    if ((which == PASS_CONSTANTS && kind == LUDO_AST_CONST) ||
        (which == PASS_TYPES && kind == LUDO_AST_TYPE_DECL &&
         kind_of(c, body) != LUDO_AST_INTERFACE)) {
        (void)ludo_check_demand(c, id);
        return;
    }
    c->pending = c->facts[id].state == LUDO_CHECK_PENDING;
    c->generics = 0;
    if (kind == LUDO_AST_TYPE_DECL && kind_of(c, body) == LUDO_AST_INTERFACE) {
        if (which == PASS_SIGNATURES) {
            ludo_check_interface(c, id, body);
        }
    } else if (kind == LUDO_AST_TYPE_DECL) {
        if (which == PASS_DISTINCTS || which == PASS_BODIES) {
            ludo_check_type_decl(c, id, which);
        }
    } else if (kind == LUDO_AST_IMPL) {
        if (which == PASS_IMPLS) {
            ludo_check_impl(c, id);
        }
    } else if (kind == LUDO_AST_FN) {
        if (which == PASS_SIGNATURES) {
            check_fn_signature(c, id);
        } else if (which == PASS_BODIES) {
            check_fn_body(c, id);
        }
    } else if (kind == LUDO_AST_EXTERN_ITEM) {
        if (which == PASS_TYPES) {
            check_extern_item(c, id);
        }
    } else if (kind != LUDO_AST_CONST) {
        /* extern fn is the C boundary's. */
        (void)ludo_check_pending(c, id, "an `extern fn`");
    }
    c->facts[id].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
}
