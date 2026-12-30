/* Statements and blocks: bindings, assignment, `return`, conditions and loops. */
#include "checker.h"

static bool is_panic_call(const checker *c, ludo_node_id id) {
    if (kind_of(c, id) != LUDO_AST_CALL) {
        return false;
    }
    ludo_node_id callee = first(c, id);
    return kind_of(c, callee) == LUDO_AST_MEMBER && kind_of(c, first(c, callee)) == LUDO_AST_ROOT &&
           named(c, callee, "panic");
}

/* ch1 6.7.2: structural, never a walk into a nested block for a value. */
bool ludo_check_diverges(const checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_RETURN || kind == LUDO_AST_ERROR) {
        return true; /* an error node was reported by the parser; not twice */
    }
    if (kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE) {
        return true; /* only inside a loop, which check-no-loop enforces */
    }
    if (kind == LUDO_AST_EXPR_STMT) {
        return is_panic_call(c, first(c, id));
    }
    if (kind == LUDO_AST_IF) {
        bool has_else = false;
        for (ludo_node_id branch = first(c, id); branch != 0; branch = next(c, branch)) {
            ludo_node_id head = first(c, branch);
            has_else = kind_of(c, head) == LUDO_AST_BLOCK;
            if (!ludo_check_block_diverges(c, has_else ? head : next(c, head))) {
                return false;
            }
        }
        return has_else;
    }
    if (kind == LUDO_AST_MATCH) {
        bool any = false;
        for (ludo_node_id arm = next(c, first(c, id)); arm != 0; arm = next(c, arm)) {
            any = true;
            if (!ludo_check_block_diverges(c, next(c, first(c, arm)))) {
                return false;
            }
        }
        return any;
    }
    return false; /* a loop never diverges, whatever its condition */
}

bool ludo_check_block_diverges(const checker *c, ludo_node_id block) {
    ludo_node_id last = 0;
    for (ludo_node_id it = first(c, block); it != 0; it = next(c, it)) {
        last = it;
    }
    return last != 0 && ludo_check_diverges(c, last);
}

/* A condition that is an expression, not a bind. */
static void check_bool_condition(checker *c, ludo_node_id id) {
    ludo_type_id type = ludo_check_expr(c, id, simple(LUDO_TYPE_BOOL));
    if (!ludo_check_assignable(c, type, simple(LUDO_TYPE_BOOL))) {
        /* ch2 16.4: conditions are bool only, no truthiness. */
        ludo_check_report_type(c, id, "bootstrap:check-condition", "a condition must be bool",
                               type);
    }
}

/* ch3 7.4.3: a bound view needs an origin that is still there afterwards. */
static origins bound_origins(checker *c, ludo_node_id init, ludo_type_id type) {
    if (soft(c, c->facts[init].type)) {
        return (origins){0};
    }
    if (!ludo_check_carries_view(c, type)) {
        return ludo_check_move_only(c, type) || is_facade(c, type, LUDO_FACADE_SCRATCH)
                   ? ludo_check_arenas(c, ludo_check_derive(c, init)) /* ch3 7.5 */
                   : (origins){0};
    }
    origins from = ludo_check_derive(c, init);
    if (from.temporary) {
        ludo_check_report(c, init, "bootstrap:check-temporary-view",
                          "this view reads a value no binding holds; bind the value first", 0);
    }
    return from;
}

/* What a binding condition binds, read before the name is in scope. */
typedef struct condition_bind {
    ludo_node_id def; /* 0 for a plain bool condition, which binds nothing */
    ludo_type_id type;
    bool mutable_place;
    origins from;
} condition_bind;

/* ch2 9.8: `e := <?T>` binds e: T. The caller decides where e is in scope. */
static condition_bind check_condition(checker *c, ludo_node_id id) {
    if (kind_of(c, id) != LUDO_AST_BIND_CONDITION) {
        check_bool_condition(c, id);
        return (condition_bind){0};
    }
    ludo_node_id init = first(c, id);
    ludo_type_id type = ludo_check_expr(c, init, 0);
    condition_bind bound = {.def = id, .type = type};
    if (soft(c, type)) {
        return bound;
    }
    if (tkind(c, type) != LUDO_TYPE_OPTIONAL) {
        ludo_check_report_type(c, init, "bootstrap:check-condition",
                               "a condition binds only from a ?T", type);
        bound.type = simple(LUDO_TYPE_INVALID);
        return bound;
    }
    bound.type = type_at(c, type)->inner;
    bound.mutable_place =
        ludo_check_is_view(c, bound.type) && ludo_check_writable(c, init); /* ch3 6.8 */
    bound.from = bound_origins(c, init, bound.type);
    ludo_check_consume(c, init, bound.type, false); /* ch3 3.1.1: the payload moves out */
    return bound;
}

static void bind_condition(checker *c, condition_bind bound) {
    if (bound.def != 0) {
        ludo_check_bind(c, bound.def, bound.type, bound.mutable_place, false);
        ludo_check_derives(c, bound.from);
    }
}

/* ch1 6.3, ch3 14.2-14.3: a returned group is taken apart whole. */
static void check_destructure(checker *c, ludo_node_id bindings, ludo_node_id init) {
    ludo_type_id type = ludo_check_grouped(c, init, 0);
    const ludo_type *group = type_at(c, type);
    bool grouped = group->kind == LUDO_TYPE_GROUP;
    if (!grouped && !soft(c, type)) {
        ludo_check_report(c, init, "bootstrap:check-group",
                          "this yields one value, so it binds one name", init);
    } else if (grouped && child_count(c, bindings) != group->param_count) {
        ludo_check_report(c, bindings, "bootstrap:check-group",
                          "destructuring names every returned value, or `_`", init);
        grouped = false;
    }
    ludo_type_id other = grouped || soft(c, type) ? type : simple(LUDO_TYPE_INVALID);
    size_t i = 0;
    for (ludo_node_id it = first(c, bindings); it != 0; it = next(c, it), i++) {
        ludo_type_id part = grouped ? group->params[i] : other;
        if (kind_of(c, it) == LUDO_AST_IDENT) {
            origins from = bound_origins(c, init, part);
            ludo_check_bind(c, it, part,
                            ludo_check_is_view(c, part) && ludo_check_writable(c, init), false);
            ludo_check_derives(c, from);
        }
    }
}

/* Whether a value of this type holds one of kind, and by which fields. A
   type's parts are searched once per search, so a List of itself ends it. */
static bool reaches(checker *c, ludo_type_id type, ludo_type_kind kind, spelling *out) {
    const ludo_type *t = type_at(c, type);
    while (t->kind != kind && one_inner(t->kind) && t->kind != LUDO_TYPE_HANDLE) {
        t = type_at(c, t->inner);
    }
    if (t->kind == LUDO_TYPE_FALLIBLE) {
        return reaches(c, t->inner, kind, out) || reaches(c, t->error, kind, out);
    }
    if (t->kind == kind || (t->kind != LUDO_TYPE_STRUCT && t->kind != LUDO_TYPE_ENUM) ||
        c->settled[t->decl].searched == c->searches) {
        return t->kind == kind;
    }
    c->settled[t->decl].searched = c->searches;
    ludo_node_id body = at(c, t->decl)->last_child;
    bool field = kind_of(c, body) == LUDO_AST_STRUCT;
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        size_t before = out->length;
        size_t count = 0;
        const char *text = text_of(c, part, &count);
        ludo_check_append(out, ".", 1);
        ludo_check_append(out, text, count);
        for (ludo_node_id it = field ? part : first(c, part); it != 0;
             it = field ? 0 : next(c, it)) {
            if (reaches(c, c->facts[it].type, kind, out)) {
                return true;
            }
        }
        out->length = before;
    }
    return false;
}

/* Whether what name holds reaches one of kind; out is then its field path. */
bool ludo_check_holds(checker *c, ludo_node_id name, ludo_type_id type, ludo_type_kind kind,
                      spelling *out) {
    words root = words_of(c, name);
    ludo_check_append(out, root.text, root.length);
    c->searches++;
    return reaches(c, type, kind, out);
}

/* ch5 3.7: neither a top-level binding nor a persist holds a Target. */
ludo_type_id ludo_check_held(checker *c, ludo_node_id at_node, ludo_node_id name,
                             ludo_type_id type) {
    spelling path = {0};
    if (!ludo_check_holds(c, name, type, LUDO_TYPE_TARGET, &path)) {
        return type;
    }
    ludo_check_report_text(
        c, at_node, "bootstrap:check-stored-target",
        "the runner lends a `Target` to one frame, so nothing outside it holds one", spelled(&path),
        words_of(c, name));
    return simple(LUDO_TYPE_INVALID);
}

static void check_binding(checker *c, ludo_node_id id) {
    ludo_node_id bindings = first(c, id);
    ludo_node_id type_node = next(c, bindings);
    ludo_node_id init = next(c, type_node);
    if (init == 0) {
        init = type_node;
        type_node = 0;
    }
    if (child_count(c, bindings) != 1) {
        if (type_node != 0) {
            (void)ludo_check_expr(c, init, 0);
            (void)ludo_check_pending(
                c, id, "one type written for several names"); /* one annotation over several names:
                                                                 no such form */
            return;
        }
        check_destructure(c, bindings, init);
        return;
    }
    ludo_node_id name = first(c, bindings);
    ludo_type_id type;
    bool mutable_place = false;
    if (type_node != 0) {
        mutable_place = kind_of(c, type_node) == LUDO_AST_MUTABLE_TYPE;
        type = ludo_check_resolve_type(c, type_node);
        ludo_type_id got = ludo_check_expr(c, init, type);
        if (!ludo_check_assignable(c, got, type)) {
            ludo_check_report(c, init, "bootstrap:check-mismatch",
                              "the initialiser does not have the annotated type", name);
        } else if (mutable_place && ludo_check_is_view(c, type) && !ludo_check_writable(c, init) &&
                   !ludo_check_report_string_written(c, init)) {
            ludo_check_report(c, init, "bootstrap:check-unmarked-mutation",
                              "a writable view needs the mark after its origin's name", name);
        }
    } else {
        if (scope_of(c, id)->explicit_module && kind_of(c, name) == LUDO_AST_IDENT) {
            /* ch1 11.3 entry 1. A destructuring has no typed form to ask for. */
            ludo_check_report(c, name, "bootstrap:check-explicit-binding",
                              "an #explicit module writes every binding's type", name);
        }
        type = ludo_check_expr(c, init, 0);
        if (tkind(c, type) == LUDO_TYPE_UNIT) {
            ludo_check_report(c, init, "bootstrap:check-mismatch",
                              "this call returns nothing to bind", name);
            type = simple(LUDO_TYPE_INVALID);
        }
        mutable_place = ludo_check_is_view(c, type) && ludo_check_writable(c, init); /* ch3 6.8 */
    }
    if (c->statement == id) {
        type = ludo_check_held(c, init, name, type);
    }
    origins from = bound_origins(c, init, type);
    ludo_check_consume(c, init, type, false);
    if (kind_of(c, name) == LUDO_AST_IDENT) {
        ludo_check_bind(c, name, type, mutable_place, false);
        ludo_check_derives(c, from);
    }
}

static void check_let(checker *c, ludo_node_id id) {
    ludo_node_id enclosing = c->let; /* a handler's block binds inside a binding */
    c->let = id;
    check_binding(c, id);
    c->let = enclosing;
}

/* ch5 4.1.4: a persist is a place that outlives the frame, not a local, so
   replacing it whole is a write into it. */
static void report_unmarked_persist(checker *c, ludo_node_id target) {
    ludo_check_report(
        c, target, "bootstrap:check-unmarked-mutation",
        "a `persist` outlives the frame, so replacing it needs the mark: `name! = value`", target);
}

/* Why this local cannot be rebound, unless it can. */
static void check_rebindable(checker *c, const local *entry, ludo_node_id target) {
    if (entry->persistent) {
        report_unmarked_persist(c, target);
    } else if (entry->constant) {
        ludo_check_report_constant(c, target, target);
    } else if (entry->element) {
        ludo_check_report(c, target, "bootstrap:check-immutable",
                          "an element is written through its mark: `x! = value`", target);
    } else if (entry->parameter) {
        ludo_check_report(c, target, "bootstrap:check-immutable",
                          "a parameter is never rebound; a ! parameter is written through its mark",
                          target);
    }
}

/* ch2 12.2.1: a local is rebound whole without a mark; writing into a place
   needs the mark at its root, and a parameter is never rebound. */
static ludo_type_id check_target(checker *c, ludo_node_id target) {
    if (kind_of(c, target) == LUDO_AST_IDENT) {
        ludo_type_id type = ludo_check_expr(c, target, 0);
        local *entry = ludo_check_lookup_local(c, target);
        if (entry != NULL) {
            check_rebindable(c, entry, target);
        } else if (!soft(c, type)) {
            ludo_check_report(c, target, "bootstrap:check-immutable",
                              "only a local binding is rebound", target);
        }
        return type;
    }
    bool marked = false;
    ludo_node_id root = ludo_check_place_root(c, target, &marked);
    ludo_type_id type = ludo_check_expr(c, target, 0);
    if (soft(c, type)) {
        return type;
    }
    if (ludo_check_report_channel_written(c, target)) {
        return simple(LUDO_TYPE_INVALID);
    }
    if (root == 0 || c->facts[target].ref == LUDO_REF_LEN ||
        (kind_of(c, target) == LUDO_AST_BRACKET && ludo_check_carries_view(c, type))) {
        /* A length and a slice are computed, not stored. */
        ludo_check_report(c, target, "bootstrap:check-not-a-place", "this cannot be assigned to",
                          target);
    } else if (tkind(c, type) != LUDO_TYPE_STRING && ludo_check_report_string_written(c, target)) {
        return simple(LUDO_TYPE_INVALID);
    } else if (!marked) {
        ludo_check_report(c, target, "bootstrap:check-unmarked-mutation",
                          "writing into a place needs the mark after its root", root);
    }
    return type;
}

/* name = value: the local is replaced whole (ch2 12.2.1), so what it held is
   gone and what derived from that dies (ch3 7.1.1), and it is alive again. */
static void check_rebind(checker *c, ludo_node_id target, ludo_node_id value) {
    const local *named_local = ludo_check_lookup_local(c, target);
    size_t index = (size_t)(named_local - c->locals);
    ludo_type_id type = named_local->type;
    c->facts[target].ref = named_local->persistent ? LUDO_REF_DECL : LUDO_REF_LOCAL;
    c->facts[target].target = named_local->def;
    c->facts[target].type = type;
    check_rebindable(c, named_local, target);
    ludo_type_id got = ludo_check_expr(c, value, type);
    if (!ludo_check_assignable(c, got, type)) {
        ludo_check_report(c, value, "bootstrap:check-mismatch",
                          "the value does not have the place's type", value);
    }
    origins from = bound_origins(c, value, type);
    ludo_check_consume(c, value, type, false);
    local *entry = &c->locals[index];
    if (ludo_check_is_view(c, type) && entry->mutable_place && !ludo_check_writable(c, value) &&
        !soft(c, got) && !ludo_check_report_string_written(c, value)) {
        ludo_check_report(c, value, "bootstrap:check-unmarked-mutation",
                          "a writable view needs the mark after its origin's name", target);
    }
    ludo_check_lent(c, target, entry);
    if (entry->parameter) {
        return;
    }
    ludo_check_kill(c, entry->def, target, DEAD_REBOUND);
    if (entry->tracked &&
        ludo_check_remember(c, &c->takes, &c->take_count, &c->take_capacity, index, entry)) {
        ludo_check_record(c, EVENT_TAKE, entry->def, target);
        entry->dead = ALIVE;
        entry->reported = false;
        entry->origins = from.ids;
        entry->origin_count = from.count;
    }
}

static void check_assign(checker *c, ludo_node_id id) {
    ludo_node_id target = first(c, id);
    ludo_node_id value = next(c, target);
    if (kind_of(c, target) == LUDO_AST_DISCARD) {
        (void)ludo_check_expr(c, value, 0); /* ch1 2.2: any value, must-use or not */
        return;
    }
    if (kind_of(c, id) == LUDO_AST_ASSIGN && kind_of(c, target) == LUDO_AST_IDENT &&
        ludo_check_lookup_local(c, target) != NULL) {
        check_rebind(c, target, value);
        return;
    }
    ludo_type_id type = check_target(c, target);
    if (kind_of(c, id) == LUDO_AST_COMPOUND_ASSIGN) {
        static const ludo_token_kind ops[] = {LUDO_TOK_PLUS, LUDO_TOK_MINUS, LUDO_TOK_STAR,
                                              LUDO_TOK_SLASH, LUDO_TOK_PERCENT};
        ludo_token_kind op = token_kind(c, id);
        size_t index = (size_t)op - (size_t)LUDO_TOK_PLUS_EQ;
        ludo_type_id hint = op == LUDO_TOK_STAR_EQ ? ludo_check_scalar_of(c, type) : type;
        ludo_type_id got = ludo_check_expr(c, value, hint);
        if (index < sizeof ops / sizeof ops[0]) {
            (void)ludo_check_arithmetic(c, id, ops[index], type, got); /* ch1 6.5: a = a op b */
        }
        return;
    }
    ludo_type_id got = ludo_check_expr(c, value, type);
    bool field = kind_of(c, target) == LUDO_AST_MEMBER;
    if (!(field && ludo_check_widens(c, got, type)) && !ludo_check_assignable(c, got, type)) {
        ludo_check_report(c, value, "bootstrap:check-mismatch",
                          "the value does not have the place's type", value);
    }
    ludo_check_scratch_escape(c, value, type);
    ludo_check_consume(c, value, type, false);
    bool marked = false;
    ludo_node_id root = ludo_check_place_root(c, target, &marked);
    local *entry = root != 0 ? ludo_check_lookup_local(c, root) : NULL;
    if (ludo_check_move_only(c, type) || tkind(c, type) == LUDO_TYPE_ARRAY) {
        ludo_check_lent(c, target, entry);
    }
    if (entry != NULL && ludo_check_carries_view(c, type)) {
        /* ch3 6.3.2: a descriptor's text, replaced. */
        origins from = bound_origins(c, value, type);
        for (size_t i = 0; i < from.count && entry->parameter; i++) {
            if (from.ids[i] != entry->def) {
                ludo_check_report(
                    c, value, "bootstrap:check-view-escape",
                    "the caller keeps what is written through a `!` parameter, so a view "
                    "written there derives from that parameter",
                    root); /* ch3 7.1.3 */
                break;
            }
        }
        origins both =
            ludo_check_unite(c, (origins){entry->origins, entry->origin_count, false}, from);
        entry->origins = both.ids;
        entry->origin_count = both.count;
    }
}

/* ch2 10.6.1: a fallible function returns its success or its error set, and
   the static type of the value picks which. */
static ludo_type_id return_hint(const checker *c) {
    return tkind(c, c->result) == LUDO_TYPE_FALLIBLE ? type_at(c, c->result)->inner : c->result;
}

static bool returnable(checker *c, ludo_type_id got) {
    if (tkind(c, c->result) == LUDO_TYPE_FALLIBLE && got != c->result) {
        const ludo_type *fallible = type_at(c, c->result);
        return got == fallible->error || ludo_check_widens(c, got, fallible->inner) ||
               ludo_check_assignable(c, got, fallible->inner);
    }
    return ludo_check_widens(c, got, c->result) || ludo_check_assignable(c, got, c->result);
}

/* ch3 6.5-6.7: what a function returns as a view derives from its receiver,
   its first parameter, or from the constant blob, which derives from none. */
static void check_returned_view(checker *c, ludo_node_id value, ludo_type_id want) {
    ludo_type_id got = c->facts[value].type;
    bool failure = tkind(c, c->result) == LUDO_TYPE_FALLIBLE && got == type_at(c, c->result)->error;
    bool arena = ludo_check_move_only(c, got) && !ludo_check_carries_view(c, want);
    if ((!ludo_check_carries_view(c, want) && !arena) || soft(c, got) || failure) {
        return;
    }
    origins from = ludo_check_derive(c, value);
    from = arena ? ludo_check_arenas(c, from) : from;
    bool allowed = !from.temporary;
    for (size_t i = 0; i < from.count; i++) {
        allowed = allowed && from.ids[i] == c->receiver;
    }
    if (!allowed && arena) {
        ludo_check_report(
            c, value, "bootstrap:check-scratch-escape",
            "a container allocated from `Scratch` is returned only when that is the receiver, "
            "the first parameter",
            0); /* ch3 9.7.1 */
    } else if (!allowed) {
        ludo_check_report(c, value, "bootstrap:check-view-return",
                          "a returned view derives from the receiver, the first parameter", 0);
    }
}

/* What a `return` moved is gone with the function: the text after it runs only
   where it did not return. from: the event count before the return. */
static void forget_moves(checker *c, size_t from) {
    for (size_t i = 0; i < c->local_count; i++) {
        if (c->locals[i].dead == DEAD_MOVED && c->locals[i].dead_at > from) {
            c->locals[i].dead = ALIVE;
        }
    }
    for (size_t e = from; e < c->event_count; e++) {
        if (c->events[e].kind == EVENT_KILL && c->events[e].why == DEAD_MOVED) {
            c->events[e].def = 0;
        }
    }
}

/* The values of a `return`, or a body's tail. */
static void check_returned(checker *c, ludo_node_id id, ludo_node_id value) {
    if (tkind(c, c->result) == LUDO_TYPE_GROUP && next(c, value) == 0 &&
        kind_of(c, value) == LUDO_AST_CALL) {
        /* ch3 14.2: `return g()` hands a whole group on, unchanged. */
        ludo_type_id got = ludo_check_grouped(c, value, 0);
        if (got != c->result && !soft(c, got)) {
            ludo_check_report(
                c, value, "bootstrap:check-group",
                "this function returns a group: write every value, or call one that returns it",
                value);
        } else {
            check_returned_view(c, value, c->result);
        }
        return;
    }
    bool grouped = tkind(c, c->result) == LUDO_TYPE_GROUP;
    size_t count = 0;
    for (ludo_node_id it = value; it != 0; it = next(c, it)) {
        count++;
    }
    if (count != (grouped ? type_at(c, c->result)->param_count : 1) && !soft(c, c->result)) {
        ludo_check_report(c, id, "bootstrap:check-arity",
                          "this returns a different number of values from the signature", 0);
        return;
    }
    size_t i = 0;
    size_t start = c->event_count;
    /* A group has no more (resolve_returns). A signature that is in error itself takes any
       number, and what is past these is not asked whether its views are kept. */
    size_t ends[16] = {0};
    const size_t most = sizeof ends / sizeof ends[0];
    for (ludo_node_id it = value; it != 0; it = next(c, it), i++) {
        ludo_type_id want = grouped ? type_at(c, c->result)->params[i] : return_hint(c);
        ludo_type_id got = ludo_check_expr(c, it, want);
        if (grouped ? !ludo_check_widens(c, got, want) && !ludo_check_assignable(c, got, want)
                    : !returnable(c, got)) {
            ludo_check_report(c, it, "bootstrap:check-mismatch",
                              "this is not the function's return type", it);
            continue;
        }
        check_returned_view(c, it, want);
        ludo_check_consume(c, it, want, true);
        if (i < most) {
            ends[i] = c->event_count;
        }
    }
    i = 0;
    for (ludo_node_id it = value; it != 0 && i < most; it = next(c, it), i++) {
        if (ends[i] != 0) {
            ludo_check_view_kept(c, it, ends[i]);
        }
    }
    forget_moves(c, start);
}

/* ch5 2.2.1: no function encloses the top level. */
void ludo_check_exit(checker *c, ludo_node_id id) {
    ludo_check_report(c, id, "bootstrap:check-top-level-return",
                      "top level is in no function, so there is nothing to return from", 0);
}

static void check_return(checker *c, ludo_node_id id) {
    ludo_node_id value = first(c, id);
    if (c->top_level) {
        ludo_check_exit(c, id);
        return;
    }
    if (value == 0) {
        if (tkind(c, c->result) != LUDO_TYPE_UNIT && !soft(c, c->result)) {
            ludo_check_report(c, id, "bootstrap:check-mismatch", "this function returns a value",
                              id);
        }
        return;
    }
    check_returned(c, id, value);
}

/* The container a loop's subject names, when a loop over it lends it. */
static bool lend(checker *c, ludo_node_id subject, ludo_type_id type) {
    bool marked = false;
    ludo_node_id root = ludo_check_place_root(c, subject, &marked);
    const local *entry = root != 0 ? ludo_check_lookup_local(c, root) : NULL;
    if (entry == NULL || (tkind(c, type) != LUDO_TYPE_ARRAY && tkind(c, type) != LUDO_TYPE_LIST)) {
        return false;
    }
    ludo_node_id *grown = grow(c, c->lent, c->lent_count, &c->lent_capacity, sizeof *c->lent);
    if (grown == NULL) {
        return false;
    }
    c->lent = grown;
    c->lent[c->lent_count++] = entry->def;
    return true;
}

/* ch3 12.1, 12.4: a loop over items has one name, and one over their pairs has two. False once
   reported. */
static bool names_fit(checker *c, ludo_node_id bindings, bool pairs) {
    if (child_count(c, bindings) == (pairs ? 2u : 1u)) {
        return true;
    }
    if (pairs) {
        ludo_check_report(c, bindings, "bootstrap:check-loop-names",
                          "`pairs()` gives two values, the index and the item", 0);
    } else {
        ludo_check_report(c, bindings, "bootstrap:check-loop-names",
                          "this loop gives one value: `xs.pairs()` gives each item's index too", 0);
    }
    return false;
}

static void check_for(checker *c, ludo_node_id id) {
    ludo_node_id bindings = first(c, id);
    ludo_node_id subject = next(c, bindings);
    ludo_node_id block = next(c, subject);
    c->loop_subject = subject;
    ludo_type_id type = ludo_check_expr(c, subject, 0);
    bool pairs = c->facts[first(c, subject)].ref == LUDO_REF_PAIRS;
    if (pairs) { /* it goes over the items of xs, by every rule of a loop over xs */
        subject = first(c, first(c, subject));
    }
    bool range = tkind(c, type) == LUDO_TYPE_RANGE || tkind(c, type) == LUDO_TYPE_REV_RANGE;
    scope outer = ludo_check_enter_scope(c);
    ludo_type_id element = simple(LUDO_TYPE_PENDING);
    bool places = has_elements(c, type) && ludo_check_writable(c, subject); /* ch3 12.2 */
    bool iterates = range || has_elements(c, type) || tkind(c, type) == LUDO_TYPE_CHARS;
    if (iterates && !names_fit(c, bindings, pairs)) {
        element = simple(LUDO_TYPE_INVALID);
    } else if (iterates && (places || !ludo_check_move_only(c, type_at(c, type)->inner))) {
        element = type_at(c, type)->inner;
    } else {
        /* No clause says what `for x in xs` binds when an x cannot be copied. */
        element = ludo_check_pending(c, id,
                                     iterates ? "a `for` over values that cannot be copied"
                                              : "a `for` over what has no items");
    }
    origins origin = places ? ludo_check_derive(c, subject) : (origins){0};
    size_t held = c->local_count;
    if (ludo_check_carries_view(c, type)) {
        /* ch3 7.2.1: every turn reads the subject, so it is held as a local
           with no name while the body runs. */
        origins from = ludo_check_derive(c, subject);
        ludo_check_bind(c, id, type, false, false);
        c->facts[id] = (ludo_node_fact){0};
        if (c->local_count != held) {
            c->locals[held].length = 0;
        }
        ludo_check_derives(c, from);
    }
    c->facts[id].index = places ? 1 : 0; /* after the bind above, which writes this fact too */
    bool lent = lend(c, subject, type);
    loop enclosing = ludo_check_enter_loop(c); /* each turn binds its own element */
    ludo_node_id item = first(c, bindings);
    if (pairs && next(c, item) != 0) {
        if (kind_of(c, item) == LUDO_AST_IDENT) {
            ludo_check_bind(c, item, simple(LUDO_TYPE_USIZE), false, false);
        }
        item = next(c, item);
    }
    for (ludo_node_id it = item; it != 0; it = next(c, it)) {
        if (kind_of(c, it) == LUDO_AST_IDENT) {
            size_t before = c->local_count;
            ludo_check_bind(c, it, element, places, places);
            if (places && c->local_count != before) {
                c->locals[before].element = true;
                c->locals[before].tracked = true; /* a view of the element */
                ludo_check_derives(c, origin);
            }
        }
    }
    ludo_check_block(c, block);
    ludo_check_leave_loop(c, enclosing);
    c->lent_count -= lent ? 1u : 0u;
    if (ludo_check_carries_view(c, type) && held < c->local_count &&
        c->locals[held].dead != ALIVE) {
        ludo_check_report_dead(c, &c->locals[held], subject);
    }
    ludo_check_leave_scope(c, outer);
}

static void check_if(checker *c, ludo_node_id id) {
    for (ludo_node_id branch = first(c, id); branch != 0; branch = next(c, branch)) {
        ludo_node_id head = first(c, branch);
        scope outer = ludo_check_enter_scope(c);
        if (kind_of(c, head) != LUDO_AST_BLOCK) {
            bind_condition(c, check_condition(c, head));
            head = next(c, head);
        }
        ludo_check_block(c, head);
        ludo_check_leave_scope(c, outer);
    }
}

/* ch1 6.13-6.14, ch2 9.8: a bound name is in scope where the check succeeded,
   which is the statement under `if` and what follows it under `unless`. */
static void check_modifier(checker *c, ludo_node_id id) {
    ludo_node_id statement = first(c, id);
    bool runs_when_bound = token_kind(c, id) == LUDO_TOK_KW_IF;
    condition_bind bound = check_condition(c, next(c, statement));
    scope outer = ludo_check_enter_scope(c); /* the statement may not run (ch3 7.2.1) */
    if (runs_when_bound) {
        bind_condition(c, bound);
    }
    ludo_check_statement(c, statement);
    ludo_check_leave_scope(c, outer);
    if (bound.def != 0 && !ludo_check_diverges(c, statement)) {
        ludo_check_report(c, statement, "bootstrap:check-modifier-falls-through",
                          "a statement whose modifier binds a name must diverge", bound.def);
    }
    if (!runs_when_bound) {
        bind_condition(c, bound);
    }
}

void ludo_check_statement(checker *c, ludo_node_id id) {
    switch (kind_of(c, id)) {
    case LUDO_AST_LET:
        check_let(c, id);
        return;
    case LUDO_AST_ASSIGN:
    case LUDO_AST_COMPOUND_ASSIGN:
        check_assign(c, id);
        return;
    case LUDO_AST_EXPR_STMT:
        if (tkind(c, ludo_check_expr(c, first(c, id), 0)) == LUDO_TYPE_FALLIBLE) {
            /* ch2 10.11, ch3 15.3: discarding costs one token. */
            ludo_check_report(c, id, "bootstrap:check-unused-fallible",
                              "a fallible value is handled, propagated, or discarded with `_ =`",
                              first(c, id));
        }
        return;
    case LUDO_AST_TAIL: {
        ludo_node_id value = first(c, id);
        if (is_panic_call(c, value)) {
            (void)ludo_check_expr(c, value, 0); /* ch6 12.2.6: it yields no value to return */
            return;
        }
        if (tkind(c, c->result) == LUDO_TYPE_UNIT &&
            tkind(c, ludo_check_expr(c, value, c->result)) == LUDO_TYPE_FALLIBLE) {
            ludo_check_report(c, id, "bootstrap:check-unused-fallible",
                              "a fallible value is handled, propagated, or discarded with `_ =`",
                              value);
        } else if (tkind(c, c->result) != LUDO_TYPE_UNIT) {
            check_returned(c, id, value);
        } else if (!returnable(c, c->facts[value].type)) {
            ludo_check_report(c, value, "bootstrap:check-mismatch",
                              "this is not the function's return type", value);
        }
        return;
    }
    case LUDO_AST_RETURN:
        check_return(c, id);
        return;
    case LUDO_AST_MODIFIER:
        check_modifier(c, id);
        return;
    case LUDO_AST_IF:
        check_if(c, id);
        return;
    case LUDO_AST_WHILE: {
        ludo_node_id condition = first(c, id);
        scope outer = ludo_check_enter_scope(c);
        loop enclosing = ludo_check_enter_loop(c); /* the condition is read every turn */
        bind_condition(c, check_condition(c, condition));
        ludo_check_block(c, next(c, condition));
        ludo_check_leave_loop(c, enclosing);
        ludo_check_leave_scope(c, outer);
        return;
    }
    case LUDO_AST_FOR:
        check_for(c, id);
        return;
    case LUDO_AST_MATCH:
        ludo_check_match(c, id);
        return;
    case LUDO_AST_BREAK:
    case LUDO_AST_CONTINUE:
        ludo_check_jump(c, id);
        return;
    case LUDO_AST_ERROR:
        return;
    case LUDO_AST_DEFER:
    case LUDO_AST_UNSAFE:
    case LUDO_AST_BLOCK:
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
    case LUDO_AST_FALLIBLE_TYPE:
    case LUDO_AST_BINDINGS:
    case LUDO_AST_BRANCH:
    case LUDO_AST_BIND_CONDITION:
    case LUDO_AST_ARM:
    case LUDO_AST_PATTERN_IDENT:
    case LUDO_AST_PATTERN_VARIANT:
    case LUDO_AST_PATTERN_QUALIFIED:
    case LUDO_AST_PATTERN_STRUCT:
    case LUDO_AST_PATTERN_FIELD:
    case LUDO_AST_PATTERN_LITERAL:
    case LUDO_AST_PATTERN_DISCARD:
    case LUDO_AST_IDENT:
    case LUDO_AST_ROOT:
    case LUDO_AST_DISCARD:
    case LUDO_AST_LITERAL:
    case LUDO_AST_UNARY:
    case LUDO_AST_BINARY:
    case LUDO_AST_CAST:
    case LUDO_AST_MEMBER:
    case LUDO_AST_OPTIONAL_MEMBER:
    case LUDO_AST_CALL:
    case LUDO_AST_BRACKET:
    case LUDO_AST_MARK:
    case LUDO_AST_DEREF:
    case LUDO_AST_GROUP:
    case LUDO_AST_AGGREGATE:
    case LUDO_AST_NAMED_ITEM:
    case LUDO_AST_KEYED_ITEM:
    case LUDO_AST_RESCUE:
    case LUDO_AST_HANDLER:
        (void)ludo_check_pending(c, id,
                                 kind_of(c, id) == LUDO_AST_UNSAFE
                                     ? "an `unsafe` block"
                                     : "`defer`"); /* defer and unsafe are later bands' */
        return;
    }
}

void ludo_check_block(checker *c, ludo_node_id block) {
    scope outer = ludo_check_enter_scope(c);
    for (ludo_node_id it = first(c, block); it != 0 && !c->exhausted; it = next(c, it)) {
        ludo_check_statement(c, it);
    }
    ludo_check_leave_scope(c, outer);
}
