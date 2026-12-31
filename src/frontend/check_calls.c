/* Calls: the arguments against the parameters, and what is called. That is a
   function, a method, a function value, a variant or a name under `$.`. */
#include "checker.h"

/* Only a parameter default (ch1 5.9) lets a call pass fewer arguments, and
   passing one is not built yet. */
ludo_type_id ludo_check_missing_arguments(checker *c, ludo_node_id call, size_t count,
                                          ludo_node_id params_node) {
    ludo_node_id param = first(c, params_node);
    for (size_t i = 0; param != 0 && i < count; i++) {
        param = next(c, param);
    }
    for (; param != 0; param = next(c, param)) {
        if (next(c, first(c, param)) == 0) {
            break;
        }
    }
    if (params_node != 0 && param == 0) {
        return ludo_check_pending(
            c, call, "a call that leaves out a parameter with a default"); /* every missing one has
                                                                              a default */
    }
    ludo_check_report(c, call, "bootstrap:check-arity", "this call passes too few arguments", call);
    return simple(LUDO_TYPE_INVALID);
}

/* The type of one argument, given what it is wanted as. */
ludo_type_id ludo_check_argument(checker *c, arguments args, ludo_node_id it, ludo_type_id want) {
    return it == args.receiver ? c->facts[it].type : ludo_check_expr(c, it, want);
}

/* A `!` argument is the caller's place itself, which nothing converts: only a
   container lent as a view has another type than its parameter (ch3 6.1). */
bool ludo_check_same_place(const checker *c, ludo_type_id got, ludo_type_id want) {
    return got == want || tkind(c, want) == LUDO_TYPE_VIEW || soft(c, got) || soft(c, want);
}

ludo_type_id ludo_check_args(checker *c, ludo_node_id call, arguments args, callable to) {
    const ludo_type *fn = to.fn;
    handover list[17] = {{0}};
    size_t count = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it)) {
        count++;
    }
    if (count + to.optional < fn->param_count) {
        return ludo_check_missing_arguments(c, call, count, to.params);
    }
    if (count > fn->param_count) {
        ludo_check_report(c, call, "bootstrap:check-arity", "this call passes too many arguments",
                          call);
        return simple(LUDO_TYPE_INVALID);
    }
    size_t i = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        ludo_type_id want = fn->params[i];
        size_t start = it == args.receiver ? args.start : c->event_count;
        bool marked = (fn->marks >> i & 1u) != 0; /* ch2 7.1.1 */
        ludo_type_id got = ludo_check_argument(c, args, it, want);
        if (!ludo_check_widens(c, got, want) &&
            (!ludo_check_assignable(c, got, want) ||
             (marked && !ludo_check_same_place(c, got, want)))) {
            ludo_check_report(c, it, "bootstrap:check-mismatch", "this argument has the wrong type",
                              it);
        }
        list[i] = ludo_check_pass_to(c, it, want, marked,
                                     i == 0 && ludo_check_carries_view(c, fn->inner), start);
    }
    list[i].start = c->event_count;
    ludo_check_views_at_call(c, args, list);
    return fn->inner;
}

/* ch5 9.3.1, 9.4: once, as a statement of the entry file's top level, with the
   style written there, because the window opens with it before that runs. */
static void check_set_canvas(checker *c, ludo_node_id id, ludo_node_id callee, ludo_node_id style) {
    if (c->statement == 0 || kind_of(c, c->statement) != LUDO_AST_EXPR_STMT ||
        first(c, c->statement) != id) {
        ludo_check_report(
            c, id, "bootstrap:check-canvas-site",
            "the canvas is set by a statement of the entry file's top level, and nowhere else",
            callee);
        return;
    }
    if (c->canvas_call != 0) {
        ludo_check_report(c, id, "bootstrap:check-canvas-site", "the canvas is set once", callee);
        ludo_check_also(c, c->canvas_call, "it was set here");
        return;
    }
    c->canvas_call = id;
    if (style != 0 && !soft(c, c->facts[style].type) &&
        c->facts[style].ref != LUDO_REF_FACADE_VARIANT) {
        ludo_check_report(
            c, style, "bootstrap:check-canvas-style",
            "the window opens with this style before top level runs, so write it here", style);
    }
}

/* The call of one row of ludo_facade_calls. */
static ludo_type_id check_facade_row(checker *c, ludo_node_id id, size_t row, arguments args) {
    ludo_node_id callee = first(c, id);
    ludo_type_id params[4] = {0};
    for (size_t k = 0; k < ludo_facade_calls[row].count; k++) {
        params[k] = ludo_check_signature_type_of(c, ludo_facade_calls[row].params[k]);
    }
    ludo_type_id gives = ludo_check_signature_type_of(c, ludo_facade_calls[row].result);
    if (ludo_facade_calls[row].yields.kind != LUDO_TYPE_NONE) {
        const ludo_type_id error = type_at(c, gives)->error;
        const ludo_type_id inner = ludo_check_signature_type_of(c, ludo_facade_calls[row].yields);
        gives = ludo_check_intern(
            c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE, .inner = inner, .error = error});
    }
    ludo_type fn = {.kind = LUDO_TYPE_FN,
                    .inner = gives,
                    .params = params,
                    .param_count = ludo_facade_calls[row].count,
                    .marks = ludo_facade_calls[row].marked ? 1u : 0u};
    c->facts[callee].ref = ludo_facade_calls[row].ref;
    c->facts[callee].index = ludo_facade_calls[row].index;
    ludo_type_id result = ludo_check_args(
        c, id, args, (callable){.fn = &fn, .optional = ludo_facade_calls[row].optional});
    if (ludo_facade_calls[row].ref == LUDO_REF_FACADE &&
        ludo_facade_calls[row].index == LUDO_FACADE_SET_CANVAS) {
        check_set_canvas(c, id, callee, first_argument(args));
    }
    return result;
}

/* $.name(...) and $.module.name(...). */
static ludo_type_id check_facade_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                      ludo_node_id args) {
    ludo_node_id receiver = first(c, callee);
    bool direct = is_root(c, receiver);
    for (size_t i = 0; i < ludo_facade_call_count; i++) {
        const char *module = ludo_facade_calls[i].module;
        if (named(c, callee, ludo_facade_calls[i].name) &&
            (module == NULL
                 ? direct
                 : !direct && is_root(c, first(c, receiver)) && named(c, receiver, module))) {
            return check_facade_row(c, id, i, (arguments){.rest = args});
        }
    }
    /* `$.graphics.canvas_size.f()` is a method of a value, not a call here. */
    return ludo_check_pending_path(c, id, "", callee);
}

/* A call of a declared function, of this module, through a `use` or as a
   method. */
static ludo_type_id check_fn_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                  ludo_node_id decl, arguments args) {
    c->facts[callee].ref = LUDO_REF_DECL;
    c->facts[callee].target = decl;
    if (c->facts[decl].type == 0) {
        /* A constant or a length is folding, before any signature is
           resolved, and no call folds: its caller reports it. */
        return simple(LUDO_TYPE_INVALID);
    }
    if (child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS) != 0) {
        return ludo_check_generic_call(c, id, args, decl);
    }
    if (soft(c, c->facts[decl].type)) {
        return c->facts[decl].type;
    }
    c->facts[callee].type = c->facts[decl].type;
    return ludo_check_args(c, id, args,
                           (callable){.fn = type_at(c, c->facts[decl].type),
                                      .params = child_of_kind(c, decl, LUDO_AST_PARAMS)});
}

/* ch2 13.1: the function of this name beside the receiver's type, wherever the
   call is written (ch2 13.2). */
static ludo_type_id check_ufcs(checker *c, ludo_node_id id, ludo_node_id decl, arguments args) {
    ludo_node_id callee = first(c, id);
    ludo_node_id fn = ludo_check_lookup_in(c, decl, callee);
    uint32_t index = 0;
    if (kind_of(c, fn) != LUDO_AST_FN) {
        if (ludo_check_find_field(c, decl, callee, &index) != 0) {
            return ludo_check_pending_named(
                c, id, "a call of the function in the field ",
                words_of(c, callee)); /* a function held in a field, called: no clause spells it */
        }
        ludo_check_report(c, callee, "bootstrap:check-no-such-method",
                          "the module that declares this type declares no function of this name",
                          callee);
        return simple(LUDO_TYPE_INVALID);
    }
    if (scope_of(c, fn) != scope_of(c, id) && !ludo_check_is_public(c, fn)) {
        ludo_check_report(c, callee, "bootstrap:check-private",
                          "this is not `pub`, so only the module that declares it can name it",
                          callee);
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[id].ref = LUDO_REF_UFCS;
    return check_fn_call(c, id, callee, fn, args);
}

/* ch2 7.5: the name is a binding or a constant that holds a function. */
static bool names_function_value(checker *c, ludo_node_id name) {
    const local *entry = ludo_check_lookup_local(c, name);
    ludo_node_id decl = entry == NULL ? ludo_check_lookup_decl(c, name) : 0;
    ludo_type_id type = entry != NULL                        ? entry->type
                        : kind_of(c, decl) == LUDO_AST_CONST ? c->facts[decl].type
                                                             : 0;
    return tkind(c, type) == LUDO_TYPE_FN;
}

/* value.name(...). */
static ludo_type_id check_method_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                      ludo_node_id rest) {
    ludo_node_id receiver = first(c, callee);
    if (ludo_check_is_numeric_literal(c, receiver)) {
        return ludo_check_pending(
            c, id, "a method of a number literal"); /* ch1 3.2: nothing here types it */
    }
    arguments args = {.receiver = receiver, .rest = rest, .start = c->event_count};
    ludo_type_id type = ludo_check_expr(c, receiver, 0);
    const ludo_type *t = type_at(c, type);
    if (soft(c, type)) {
        return type;
    }
    if (ludo_check_has_plain_field(c, callee, type) &&
        kind_of(c, ludo_check_lookup_in(c, t->decl, callee)) != LUDO_AST_FN &&
        ludo_check_report_joined(c, id)) {
        return simple(LUDO_TYPE_INVALID);
    }
    bool nominal_type = t->kind == LUDO_TYPE_STRUCT || t->kind == LUDO_TYPE_ENUM ||
                        (t->kind == LUDO_TYPE_DISTINCT && t->decl != 0);
    if (names_function_value(c, callee) &&
        !(nominal_type && kind_of(c, ludo_check_lookup_in(c, t->decl, callee)) == LUDO_AST_FN)) {
        ludo_check_report(c, callee, "bootstrap:check-method-value",
                          "a function value is called directly, `f(a, b)`, and never as a method",
                          callee);
        return simple(LUDO_TYPE_INVALID);
    }
    if (nominal_type) {
        return check_ufcs(c, id, t->decl, args);
    }
    if (named(c, callee, "pairs") && has_elements(c, type)) {
        if (rest != 0) {
            ludo_check_report(c, id, "bootstrap:check-arity", "this call passes too many arguments",
                              id);
            return simple(LUDO_TYPE_INVALID);
        }
        if (c->loop_subject != id) {
            return ludo_check_pending(c, id, "`pairs()` anywhere but straight after a loop's `in`");
        }
        c->facts[callee].ref = LUDO_REF_PAIRS; /* ch3 12.4 */
        c->facts[id].ref = LUDO_REF_UFCS;
        return type;
    }
    if (t->kind == LUDO_TYPE_LIST) {
        return ludo_check_list_method(c, id, args);
    }
    if (t->kind == LUDO_TYPE_TEXTBUF) {
        return ludo_check_text_method(c, id, args);
    }
    if (named(c, callee, "chars") &&
        (t->kind == LUDO_TYPE_STRING ||
         (has_elements(c, type) && t->inner == simple(LUDO_TYPE_U8)))) {
        c->facts[callee].ref = LUDO_REF_CHARS; /* ch2 17.7 */
        c->facts[id].ref = LUDO_REF_UFCS;
        if (rest != 0) {
            ludo_check_report(c, id, "bootstrap:check-arity", "this call passes too many arguments",
                              id);
            return simple(LUDO_TYPE_INVALID);
        }
        return ludo_check_wrap(c, LUDO_TYPE_CHARS, simple(LUDO_TYPE_CHAR));
    }
    /* ch6 1.7: a facade's function whose first parameter is this type. */
    for (size_t i = 0; i < ludo_facade_call_count; i++) {
        if (ludo_facade_calls[i].module != NULL && ludo_facade_calls[i].count != 0 &&
            named(c, callee, ludo_facade_calls[i].name) &&
            ludo_check_signature_type_of(c, ludo_facade_calls[i].params[0]) == type) {
            c->facts[id].ref = LUDO_REF_UFCS;
            return check_facade_row(c, id, i, args);
        }
    }
    return ludo_check_pending_named(c, id, "the method ", words_of(c, callee));
}

/* ch2 7.1: a function value is a non-capturing pointer, called directly. */
static ludo_type_id check_value_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                     ludo_type_id type) {
    if (soft(c, type)) {
        return type;
    }
    if (tkind(c, type) != LUDO_TYPE_FN) {
        if (!ludo_check_report_joined(c, id)) {
            ludo_check_report(c, callee, "bootstrap:check-not-callable", "this is not a function",
                              callee);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    return ludo_check_args(c, id, (arguments){.rest = next(c, callee)},
                           (callable){.fn = type_at(c, type)});
}

ludo_type_id ludo_check_call(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id callee = first(c, id);
    ludo_node_id args = next(c, callee);
    if (kind_of(c, callee) == LUDO_AST_MEMBER) {
        ludo_node_id receiver = first(c, callee);
        if (ludo_check_rooted(c, receiver)) {
            return check_facade_call(c, id, callee, args);
        }
        if (ludo_check_names_list(c, receiver) && named(c, callee, "from")) {
            return ludo_check_list_from(c, id, callee, expected);
        }
        ludo_node_id decl = ludo_check_type_receiver(c, receiver);
        if (decl != 0) {
            c->facts[receiver].ref = LUDO_REF_DECL;
            c->facts[receiver].target = decl;
            ludo_type_id type = ludo_check_variant_ref(c, callee, decl, true);
            if (soft(c, type)) {
                return type;
            }
            ludo_node_id variant = c->facts[callee].target;
            ludo_type_id payload[16];
            size_t count = 0;
            for (ludo_node_id it = first(c, variant); it != 0; it = next(c, it)) {
                if (count == sizeof payload / sizeof payload[0]) {
                    return ludo_check_pending(c, id, "a variant that holds more than 16 values");
                }
                if (c->facts[it].type == 0) {
                    /* As in check_fn_call: a constant folds before this enum is
                       resolved, and no call folds: its caller reports it. */
                    return simple(LUDO_TYPE_INVALID);
                }
                payload[count++] = c->facts[it].type;
            }
            if (count == 0 && ludo_check_report_joined(c, id)) {
                return simple(LUDO_TYPE_INVALID);
            }
            ludo_type ctor = {
                .kind = LUDO_TYPE_FN, .inner = type, .params = payload, .param_count = count};
            return ludo_check_args(c, id, (arguments){.rest = args}, (callable){.fn = &ctor});
        }
        const ludo_binding *bound = ludo_check_module_receiver(c, receiver);
        if (bound == NULL) {
            return check_method_call(c, id, callee, args);
        }
        decl = ludo_check_qualified(c, bound, receiver, callee);
        if (decl == 0) {
            return simple(LUDO_TYPE_INVALID);
        }
        return kind_of(c, decl) == LUDO_AST_FN
                   ? check_fn_call(c, id, callee, decl, (arguments){.rest = args})
                   : check_value_call(c, id, callee, ludo_check_decl_value(c, callee, decl));
    }
    if (ludo_check_calls_some(c, id)) {
        /* ch2 9.2: the prelude constructor, written explicitly. */
        if (args == 0 || next(c, args) != 0) {
            ludo_check_report(c, id, "bootstrap:check-arity", "`some` takes exactly one value",
                              callee);
            return simple(LUDO_TYPE_INVALID);
        }
        ludo_type_id inner = expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL
                                 ? type_at(c, expected)->inner
                                 : 0;
        ludo_type_id got = ludo_check_expr(c, args, inner);
        c->facts[callee].ref = LUDO_REF_VARIANT;
        c->facts[callee].index = 1;
        return soft(c, got) ? got : ludo_check_wrap(c, LUDO_TYPE_OPTIONAL, got);
    }
    if (kind_of(c, callee) == LUDO_AST_IDENT && ludo_check_lookup_local(c, callee) == NULL &&
        c->generics != 0) {
        ludo_node_id constraint = 0;
        uint32_t index = 0;
        ludo_node_id member = ludo_check_find_member(c, id, callee, &constraint, &index);
        if (member != 0) {
            return ludo_check_member_call(c, id, callee, member, constraint, index);
        }
        if (constraint != 0) {
            return simple(LUDO_TYPE_INVALID); /* ambiguous, and reported */
        }
    }
    if (kind_of(c, callee) == LUDO_AST_IDENT && ludo_check_lookup_local(c, callee) == NULL) {
        ludo_node_id decl = ludo_check_lookup_decl(c, callee);
        if (kind_of(c, decl) == LUDO_AST_FN) {
            return check_fn_call(c, id, callee, decl, (arguments){.rest = args});
        }
        if (decl == 0 && ludo_check_lookup_binding(c, callee) == NULL &&
            named(c, callee, "format")) {
            return ludo_check_format(c, id, args);
        }
        if (decl == 0 && ludo_check_in_unread_prelude(c, callee)) {
            return ludo_check_pending_named(c, id, "", words_of(c, callee));
        }
    }
    if (kind_of(c, callee) == LUDO_AST_LITERAL && ludo_check_report_joined(c, id)) {
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind_of(c, callee) != LUDO_AST_IDENT) {
        ludo_span second = {0};
        if (kind_of(c, callee) != LUDO_AST_OPTIONAL_MEMBER &&
            ludo_check_line_ends_after(c, callee, &second)) {
            ludo_type_id type = ludo_check_expr(c, callee, 0);
            if (!soft(c, type) && tkind(c, type) != LUDO_TYPE_FN) {
                (void)ludo_check_report_joined(c, id);
                return simple(LUDO_TYPE_INVALID);
            }
        }
        return kind_of(c, callee) == LUDO_AST_OPTIONAL_MEMBER
                   ? ludo_check_pending(c, id, "a call after `?.`")
               : kind_of(c, callee) == LUDO_AST_BRACKET &&
                       ludo_check_names_generic(c, first(c, callee))
                   ? ludo_check_pending(c, id, "a call with its types written out")
                   : ludo_check_pending(c, id, "a call of a function that an expression gives");
    }
    return check_value_call(c, id, callee, ludo_check_expr(c, callee, 0));
}
