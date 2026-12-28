/* Generics and interfaces (ch2 5, 6.7): substitution and inference, the
   instantiation cache, constraints, and what an `impl` has to match. */
#include "checker.h"

static size_t generic_index(const checker *c, ludo_node_id generics, ludo_node_id param) {
    size_t index = 0;
    for (ludo_node_id it = first(c, generics); it != 0; it = next(c, it), index++) {
        if (it == param) {
            return index;
        }
    }
    return SIZE_MAX;
}

static ludo_type_id substitute(checker *c, ludo_type_id type, ludo_node_id generics,
                               const ludo_type_id *args) {
    const ludo_type *t = type_at(c, type);
    if (t->kind == LUDO_TYPE_PARAM) {
        size_t index = generic_index(c, generics, t->decl);
        return index == SIZE_MAX ? type : args[index];
    }
    if (one_inner(t->kind)) {
        ludo_type copy = *t;
        copy.inner = substitute(c, t->inner, generics, args);
        return ludo_check_intern(c, copy);
    }
    if (t->kind == LUDO_TYPE_FALLIBLE) {
        ludo_type_id error = t->error;
        ludo_type_id inner = substitute(c, t->inner, generics, args);
        return ludo_check_intern(
            c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE, .inner = inner, .error = error});
    }
    if (t->kind != LUDO_TYPE_FN && t->kind != LUDO_TYPE_GROUP) {
        return type;
    }
    ludo_type_id params[16];
    ludo_type_kind kind = t->kind;
    size_t count = t->param_count;
    uint32_t marks = t->marks;
    ludo_type_id inner = kind == LUDO_TYPE_FN ? substitute(c, t->inner, generics, args) : 0;
    for (size_t i = 0; i < count; i++) {
        params[i] = substitute(c, type_at(c, type)->params[i], generics, args);
    }
    return ludo_check_intern(
        c,
        (ludo_type){
            .kind = kind, .inner = inner, .params = params, .param_count = count, .marks = marks});
}

static bool mentions_param(const checker *c, ludo_type_id type) {
    const ludo_type *t = type_at(c, type);
    if (t->kind == LUDO_TYPE_PARAM) {
        return true;
    }
    if (one_inner(t->kind) || t->kind == LUDO_TYPE_FN || t->kind == LUDO_TYPE_FALLIBLE ||
        t->kind == LUDO_TYPE_GROUP) {
        if (t->inner != 0 && mentions_param(c, t->inner)) {
            return true;
        }
        for (size_t i = 0; i < t->param_count; i++) {
            if (mentions_param(c, t->params[i])) {
                return true;
            }
        }
    }
    return false;
}

/* Binds the generic's parameters from one argument. False on a mismatch. */
static bool unify(checker *c, ludo_type_id param, ludo_type_id arg, ludo_node_id generics,
                  ludo_type_id *bound) {
    const ludo_type *p = type_at(c, param);
    if (soft(c, arg)) {
        return true;
    }
    if (p->kind == LUDO_TYPE_PARAM) {
        size_t index = generic_index(c, generics, p->decl);
        if (index == SIZE_MAX) {
            return param == arg;
        }
        if (bound[index] == 0) {
            bound[index] = arg;
        }
        return bound[index] == arg;
    }
    const ludo_type *a = type_at(c, arg);
    if (p->kind == LUDO_TYPE_OPTIONAL && a->kind != LUDO_TYPE_OPTIONAL) {
        return unify(c, p->inner, arg, generics, bound); /* ch2 9.11 injection */
    }
    if (p->kind == LUDO_TYPE_VIEW && has_elements(c, arg)) {
        return unify(c, p->inner, a->inner, generics, bound); /* ch3 6.1 */
    }
    if (p->kind != a->kind) {
        return false;
    }
    if (one_inner(p->kind)) {
        return p->length == a->length && unify(c, p->inner, a->inner, generics, bound);
    }
    if (p->kind == LUDO_TYPE_FALLIBLE) {
        return p->error == a->error && unify(c, p->inner, a->inner, generics, bound);
    }
    if (p->kind == LUDO_TYPE_FN) {
        if (p->param_count != a->param_count || p->marks != a->marks) {
            return false;
        }
        for (size_t i = 0; i < p->param_count; i++) {
            if (!unify(c, type_at(c, param)->params[i], type_at(c, arg)->params[i], generics,
                       bound)) {
                return false;
            }
        }
        return unify(c, type_at(c, param)->inner, type_at(c, arg)->inner, generics, bound);
    }
    return param == arg;
}

/* The instantiation cache (ch2 5.1, 5.3), keyed by (decl, type arguments).
   Types are interned, so argument lists compare by id. */
static uint32_t instantiate(checker *c, ludo_node_id decl, const ludo_type_id *args, size_t count,
                            ludo_type_id signature) {
    for (size_t i = 0; i < c->instance_count; i++) {
        const ludo_instance *entry = &c->instances[i];
        if (entry->decl == decl && entry->arg_count == count &&
            memcmp(entry->args, args, count * sizeof *args) == 0) {
            return (uint32_t)(i + 1);
        }
    }
    ludo_type_id *stored = ludo_arena_alloc(c->arena, count * sizeof *stored);
    ludo_instance *grown =
        grow(c, c->instances, c->instance_count, &c->instance_capacity, sizeof *c->instances);
    if (stored == NULL || grown == NULL || c->instance_count >= UINT32_MAX - 1) {
        c->exhausted = true;
        return 0;
    }
    memcpy(stored, args, count * sizeof *stored);
    c->instances = grown;
    c->instances[c->instance_count++] = (ludo_instance){decl, stored, count, signature};
    return (uint32_t)c->instance_count;
}

enum { MAX_CONSTRAINT_ARGS = 16 };

/* A constraint is an interface applied to written arguments (ch2 6.7.3.1).
   Returns the interface's declaration, or 0 when it is a later band's or was
   reported; the arguments' types are left on their nodes' facts. One that named
   its interface keeps it as its target either way, so that a member's name is
   still known, and its own type is soft unless constraint_args may read it. */
ludo_node_id ludo_check_resolve_constraint(checker *c, ludo_node_id id) {
    ludo_node_id head = first(c, id);
    ludo_node_id args = child_of_kind(c, id, LUDO_AST_GENERIC_ARGS);
    ludo_node_id name = head != 0 && next(c, head) != args ? next(c, head) : 0;
    if (kind_of(c, id) != LUDO_AST_NAMED_TYPE || kind_of(c, head) != LUDO_AST_IDENT ||
        (name != 0 && next(c, name) != args)) {
        (void)ludo_check_pending_path(c, id, "the interface ",
                                      id); /* an interface under `$.`: not in the program */
        return 0;
    }
    ludo_node_id decl;
    const ludo_binding *bound = name != 0 ? ludo_check_lookup_binding(c, head) : NULL;
    if (bound != NULL) {
        decl = ludo_check_qualified(c, bound, head, name);
        if (decl == 0) {
            return 0;
        }
        head = name;
    } else {
        decl = name == 0 ? ludo_check_lookup_decl(c, head) : 0;
    }
    if (kind_of(c, decl) != LUDO_AST_TYPE_DECL ||
        tkind(c, c->facts[decl].type) != LUDO_TYPE_INTERFACE) {
        ludo_check_report(c, head, "bootstrap:check-not-an-interface",
                          "a constraint names an interface", head);
        return 0;
    }
    c->facts[id].ref = LUDO_REF_DECL;
    c->facts[id].target = decl;
    c->facts[id].type = simple(LUDO_TYPE_INVALID);
    size_t count = child_count(c, args);
    if (count != child_count(c, child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS))) {
        ludo_check_report(c, id, "bootstrap:check-arity",
                          "the interface's arguments are written out, one per parameter", head);
        return 0;
    }
    if (count > MAX_CONSTRAINT_ARGS) {
        c->facts[id].type = ludo_check_pending(c, id, "a constraint with more than 16 arguments");
        return 0;
    }
    c->facts[id].type = c->facts[decl].type;
    bool settled = true;
    for (ludo_node_id it = first(c, args); it != 0; it = next(c, it)) {
        settled = !soft(c, ludo_check_resolve_type(c, it)) && settled;
    }
    return settled ? decl : 0;
}

/* The written arguments of a resolved constraint, substituted: one for each of
   the interface's parameters, which is what substitute indexes. */
static size_t constraint_args(checker *c, ludo_node_id constraint, ludo_node_id generics,
                              const ludo_type_id *bound, ludo_type_id *out) {
    size_t count = 0;
    for (ludo_node_id it = first(c, child_of_kind(c, constraint, LUDO_AST_GENERIC_ARGS));
         it != 0 && count < MAX_CONSTRAINT_ARGS; it = next(c, it)) {
        ludo_type_id type = c->facts[it].type;
        out[count++] = bound != NULL ? substitute(c, type, generics, bound) : type;
    }
    return count;
}

static bool same_args(const ludo_type_id *a, size_t an, const ludo_type_id *b, size_t bn) {
    return an == bn && (an == 0 || memcmp(a, b, an * sizeof *a) == 0);
}

/* An impl in any module, for ch2 6.7.6 puts it beside its type; or -- for a type parameter -- the
   enclosing body's own constraint (ch2 5.2: the body is checked against its constraints). */
static bool satisfied(checker *c, ludo_node_id interface, const ludo_type_id *args, size_t count) {
    for (size_t i = 0; i < c->impl_count; i++) {
        const ludo_impl *impl = &c->impls[i];
        if (impl->interface == interface && same_args(impl->args, impl->arg_count, args, count)) {
            return true;
        }
    }
    for (ludo_node_id param = first(c, c->generics); param != 0; param = next(c, param)) {
        for (ludo_node_id k = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            ludo_type_id own[MAX_CONSTRAINT_ARGS];
            size_t own_count = constraint_args(c, k, 0, NULL, own);
            if (c->facts[k].target == interface && same_args(own, own_count, args, count)) {
                return true;
            }
        }
    }
    return false;
}

/* ch2 5.5.1: a constraint member, named bare, shadows a module-level name. */
ludo_node_id ludo_check_find_member(checker *c, ludo_node_id call, ludo_node_id name,
                                    ludo_node_id *constraint, uint32_t *index) {
    ludo_node_id found = 0;
    for (ludo_node_id param = first(c, c->generics); param != 0; param = next(c, param)) {
        for (ludo_node_id k = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            if (c->facts[k].ref != LUDO_REF_DECL) {
                continue;
            }
            ludo_node_id body = child_of_kind(c, c->facts[k].target, LUDO_AST_INTERFACE);
            uint32_t i = 0;
            for (ludo_node_id member = first(c, body); member != 0; member = next(c, member), i++) {
                if (!same_name(c, member, name)) {
                    continue;
                }
                if (found != 0) {
                    ludo_check_report(c, call, "bootstrap:check-ambiguous-member",
                                      "two constraints provide this member", first(c, *constraint));
                    ludo_check_report(c, call, "bootstrap:check-ambiguous-member",
                                      "two constraints provide this member", first(c, k));
                    return 0;
                }
                found = member;
                *constraint = k;
                *index = i;
            }
        }
    }
    return found;
}

ludo_type_id ludo_check_member_call(checker *c, ludo_node_id call, ludo_node_id callee,
                                    ludo_node_id member, ludo_node_id constraint, uint32_t index) {
    if (soft(c, c->facts[member].type)) {
        return c->facts[member].type;
    }
    if (soft(c, c->facts[constraint].type)) {
        return c->facts[constraint].type;
    }
    ludo_node_id interface = c->facts[constraint].target;
    ludo_type_id args[MAX_CONSTRAINT_ARGS];
    (void)constraint_args(c, constraint, 0, NULL, args);
    ludo_type_id signature = substitute(c, c->facts[member].type,
                                        child_of_kind(c, interface, LUDO_AST_GENERIC_PARAMS), args);
    c->facts[callee].ref = LUDO_REF_MEMBER;
    c->facts[callee].target = constraint;
    c->facts[callee].index = index;
    c->facts[callee].type = signature;
    return ludo_check_args(c, call, (arguments){.rest = next(c, callee)},
                           (callable){.fn = type_at(c, signature),
                                      .params = child_of_kind(c, member, LUDO_AST_PARAMS)});
}

/* A value that ends with the call: a view, or the frame's arena (ch3 6.3, 9.7). */
static bool transient(const checker *c, ludo_type_id type) {
    ludo_type_id held = tkind(c, type) == LUDO_TYPE_OPTIONAL ? type_at(c, type)->inner : type;
    return ludo_check_carries_view(c, type) || is_facade(c, held, LUDO_FACADE_SCRATCH);
}

/* The bound type a value of this signature type would store, or 0. A parameter
   passed or returned as itself stores nothing. */
static ludo_type_id stores_transient(const checker *c, ludo_type_id type, ludo_node_id generics,
                                     const ludo_type_id *bound, bool stored_here) {
    const ludo_type *t = type_at(c, type);
    if (t->kind == LUDO_TYPE_PARAM) {
        size_t index = generic_index(c, generics, t->decl);
        return stored_here && index != SIZE_MAX && transient(c, bound[index]) ? bound[index] : 0;
    }
    if (t->kind == LUDO_TYPE_GROUP) {
        ludo_type_id found = 0;
        for (size_t i = 0; i < t->param_count && found == 0; i++) {
            found = stores_transient(c, t->params[i], generics, bound, stored_here);
        }
        return found;
    }
    bool wraps = t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE;
    return wraps || one_inner(t->kind)
               ? stores_transient(c, t->inner, generics, bound, stored_here || !wraps)
               : 0;
}

/* What the type arguments make of the signature. ch3 6.3.3: a generic stores a
   view where its signature puts the parameter into an array, a container or a
   `!` parameter. And a `!` argument has its parameter's own type. */
static bool check_bound_places(checker *c, ludo_node_id call, arguments args, ludo_node_id decl,
                               ludo_type_id signature, const ludo_type_id *bound) {
    ludo_node_id generics = child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS);
    ludo_node_id parameter = first(c, child_of_kind(c, decl, LUDO_AST_PARAMS));
    const ludo_type *written = type_at(c, c->facts[decl].type);
    ludo_type_id kept = stores_transient(c, written->inner, generics, bound, false);
    size_t i = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        bool marked = ludo_check_marked_parameter(c, parameter);
        kept = kept != 0 ? kept : stores_transient(c, written->params[i], generics, bound, marked);
        if (marked &&
            !ludo_check_same_place(c, c->facts[it].type, type_at(c, signature)->params[i])) {
            ludo_check_report(c, it, "bootstrap:check-mismatch", "this argument has the wrong type",
                              it);
            return false;
        }
        parameter = next(c, parameter);
    }
    if (kept != 0) {
        ludo_check_report_type(c, call, "bootstrap:check-stored-view",
                               "this generic stores its type parameter, and a view is never stored",
                               kept);
        return false;
    }
    return true;
}

/* ch2 10.6.1: the type that succeeds and fails alike somewhere in a signature, or 0. */
static ludo_type_id same_both_ways(const checker *c, ludo_type_id type) {
    const ludo_type *t = type_at(c, type);
    if (t->kind == LUDO_TYPE_FALLIBLE && t->inner == t->error) {
        return t->error;
    }
    const bool holds = one_inner(t->kind) || t->kind == LUDO_TYPE_FALLIBLE;
    ludo_type_id found =
        t->inner != 0 && (holds || t->kind == LUDO_TYPE_FN) ? same_both_ways(c, t->inner) : 0;
    for (size_t i = 0; i < t->param_count && found == 0; i++) {
        found = same_both_ways(c, t->params[i]);
    }
    return found;
}

/* ch3 3.3.1: a generic body copies a T, so no T stands for a type that moves.
   The rule reads the type arguments and never the body. */
static bool check_type_arguments(checker *c, ludo_node_id call, const ludo_type_id *bound,
                                 size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (ludo_check_move_only(c, bound[i])) {
            spelling name = {0};
            ludo_check_type_name(c, bound[i], &name);
            spelling path = name;
            ludo_check_move_path(c, bound[i], &path);
            ludo_check_report_text(
                c, call, "bootstrap:check-container-argument",
                "a generic function copies its type parameter, and a container is never "
                "copied",
                spelled(&path), spelled(&name));
            return false;
        }
    }
    return true;
}

/* A numeric literal, or arithmetic on nothing else: it takes its type from its
   context, and checking it records no event. */
static bool is_untyped(const checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    ludo_token_kind op = token_kind(c, id);
    if (kind == LUDO_AST_GROUP ||
        (kind == LUDO_AST_UNARY && (op == LUDO_TOK_MINUS || op == LUDO_TOK_TILDE))) {
        return is_untyped(c, first(c, id));
    }
    if (kind == LUDO_AST_BINARY &&
        (op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS || op == LUDO_TOK_STAR ||
         op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT)) {
        return is_untyped(c, first(c, id)) && is_untyped(c, next(c, first(c, id)));
    }
    return ludo_check_is_numeric_literal(c, id);
}

static ludo_type_id without_optionals(const checker *c, ludo_type_id type) {
    while (tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        type = type_at(c, type)->inner;
    }
    return type;
}

/* A bare `{...}` where the pattern says it builds elements. */
static bool is_element_literal(const checker *c, ludo_node_id id, ludo_type_id pattern) {
    ludo_type_kind kind = tkind(c, without_optionals(c, pattern));
    return kind_of(c, id) == LUDO_AST_AGGREGATE && (at(c, id)->flags & LUDO_AST_PREFIXED) == 0 &&
           (kind == LUDO_TYPE_VIEW || kind == LUDO_TYPE_ARRAY);
}

enum { MAX_TYPE_ARGUMENTS = 16 };

/* What a generic call's arguments have fixed so far (ch2 5.9). */
typedef struct inference {
    ludo_node_id generics;
    ludo_type_id bound[MAX_TYPE_ARGUMENTS];
    ludo_node_id untyped[MAX_TYPE_ARGUMENTS]; /* the first literal that waits for each */
    bool uncertain;                           /* an argument has a soft type */
} inference;

/* Reads what has a type of its own in one argument, in the order it is written,
   and leaves its literals for complete_argument. False where a type does not
   fit the pattern; at_node is then what does not. */
static bool infer_argument(checker *c, inference *from, ludo_node_id id, ludo_type_id pattern,
                           ludo_node_id *at_node) {
    if (is_untyped(c, id)) {
        const ludo_type *place = type_at(c, without_optionals(c, pattern));
        size_t index = place->kind == LUDO_TYPE_PARAM
                           ? generic_index(c, from->generics, place->decl)
                           : SIZE_MAX;
        if (index != SIZE_MAX && from->untyped[index] == 0) {
            from->untyped[index] = id;
        }
        return true;
    }
    if (is_element_literal(c, id, pattern)) {
        ludo_type_id element = type_at(c, without_optionals(c, pattern))->inner;
        for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
            ludo_ast_kind kind = kind_of(c, it);
            if (kind == LUDO_AST_NAMED_ITEM ||
                (kind == LUDO_AST_KEYED_ITEM && !ludo_check_is_fill_arm(c, it))) {
                return true; /* check_array_literal says what is wrong with it */
            }
            ludo_node_id value = kind == LUDO_AST_KEYED_ITEM ? next(c, first(c, it)) : it;
            if (!infer_argument(c, from, value, element, at_node)) {
                return false;
            }
        }
        return true;
    }
    ludo_type_id got = ludo_check_expr(c, id, 0);
    from->uncertain = from->uncertain || soft(c, got);
    *at_node = id;
    return unify(c, pattern, got, from->generics, from->bound);
}

/* Gives the literals of an argument the types the call fixed. */
static ludo_type_id complete_argument(checker *c, const inference *from, ludo_node_id id,
                                      ludo_type_id pattern) {
    ludo_type_id want = substitute(c, pattern, from->generics, from->bound);
    c->inferred = true;
    ludo_type_id got = ludo_check_expr(c, id, want);
    c->inferred = false;
    if (!ludo_check_assignable(c, got, want)) {
        ludo_check_report(c, id, "bootstrap:check-mismatch",
                          "this argument does not fit the generic", id);
        return simple(LUDO_TYPE_INVALID);
    }
    return got;
}

/* Every type parameter is fixed, or it is reported. A soft one was reported, or
   is a later band's. */
static ludo_type_id check_inferred(checker *c, ludo_node_id call, const inference *from) {
    size_t i = 0;
    for (ludo_node_id it = first(c, from->generics); it != 0; it = next(c, it), i++) {
        if (from->bound[i] != 0) {
            continue;
        }
        if (from->uncertain) {
            return simple(LUDO_TYPE_INVALID);
        }
        if (from->untyped[i] != 0) {
            ludo_check_report(c, from->untyped[i], "bootstrap:check-ambiguous-literal",
                              "nothing in this call fixes this literal's type; write it with `as`",
                              from->untyped[i]);
        } else {
            ludo_check_report(c, call, "bootstrap:check-uninferred",
                              "no argument fixes this type parameter", it);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    return 0;
}

ludo_type_id ludo_check_generic_call(checker *c, ludo_node_id call, arguments args,
                                     ludo_node_id decl) {
    ludo_node_id generics = child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS);
    inference from = {.generics = generics};
    const ludo_type_id *bound = from.bound;
    size_t count = child_count(c, generics);
    const ludo_type *fn = type_at(c, c->facts[decl].type);
    if (count > MAX_TYPE_ARGUMENTS) {
        return ludo_check_pending(c, call, "a generic function with more than 16 type parameters");
    }
    if (soft(c, c->facts[decl].type)) {
        return ludo_check_pending_with(c, call, decl);
    }
    size_t passed = child_count(c, call) - (args.receiver != 0 ? 0u : 1u);
    if (passed != fn->param_count) {
        if (passed < fn->param_count) {
            return ludo_check_missing_arguments(c, call, passed,
                                                child_of_kind(c, decl, LUDO_AST_PARAMS));
        }
        ludo_check_report(c, call, "bootstrap:check-arity", "this call passes too many arguments",
                          call);
        return simple(LUDO_TYPE_INVALID);
    }
    size_t i = 0;
    handover list[17] = {{0}};
    bool waits[17] = {false}; /* for the types that every argument fixes */
    ludo_node_id parameter = first(c, child_of_kind(c, decl, LUDO_AST_PARAMS));
    bool view_result = ludo_check_carries_view(c, fn->inner);
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        ludo_type_id want = type_at(c, c->facts[decl].type)->params[i];
        size_t start = it == args.receiver ? args.start : c->event_count;
        ludo_node_id misfit = it;
        bool open = mentions_param(c, want);
        bool fits;
        waits[i] =
            open && it != args.receiver && (is_untyped(c, it) || is_element_literal(c, it, want));
        if (open && it != args.receiver) {
            fits = infer_argument(c, &from, it, want, &misfit);
        } else {
            ludo_type_id got = ludo_check_argument(c, args, it, want);
            from.uncertain = from.uncertain || soft(c, got);
            fits = open ? unify(c, want, got, generics, from.bound)
                        : ludo_check_widens(c, got, want) || ludo_check_assignable(c, got, want);
        }
        if (!fits) {
            ludo_check_report(c, misfit, "bootstrap:check-mismatch",
                              "this argument does not fit the generic", misfit);
            return simple(LUDO_TYPE_INVALID);
        }
        list[i] = waits[i]
                      ? (handover){.start = start, .handed = c->event_count}
                      : ludo_check_pass_to(c, it, want, ludo_check_marked_parameter(c, parameter),
                                           i == 0 && view_result, start);
        parameter = parameter != 0 ? next(c, parameter) : 0;
    }
    list[i].start = c->event_count;
    ludo_type_id unfixed = check_inferred(c, call, &from);
    if (unfixed != 0) {
        return unfixed;
    }
    for (i = 0; i < count; i++) {
        if (soft(c, bound[i])) {
            return bound[i];
        }
    }
    if (!check_type_arguments(c, call, bound, count)) {
        return simple(LUDO_TYPE_INVALID);
    }
    i = 0;
    parameter = first(c, child_of_kind(c, decl, LUDO_AST_PARAMS));
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        if (waits[i]) {
            ludo_type_id want = type_at(c, c->facts[decl].type)->params[i];
            const handover read = list[i];
            if (soft(c, complete_argument(c, &from, it, want))) {
                return simple(LUDO_TYPE_INVALID);
            }
            list[i] = ludo_check_pass_to(c, it, want, ludo_check_marked_parameter(c, parameter),
                                         i == 0 && view_result, read.start);
            list[i].handed = read.handed;
        }
        parameter = parameter != 0 ? next(c, parameter) : 0;
    }
    ludo_check_views_at_call(c, args, list);
    /* ch2 5.4: every constraint, with the arguments substituted. */
    for (ludo_node_id param = first(c, generics); param != 0; param = next(c, param)) {
        for (ludo_node_id k = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            if (c->facts[k].ref != LUDO_REF_DECL || soft(c, c->facts[k].type)) {
                continue;
            }
            ludo_type_id applied[MAX_CONSTRAINT_ARGS];
            size_t applied_count = constraint_args(c, k, generics, bound, applied);
            if (!satisfied(c, c->facts[k].target, applied, applied_count)) {
                ludo_check_report(c, call, "bootstrap:check-unsatisfied",
                                  "the type argument does not satisfy this constraint",
                                  first(c, k));
                return simple(LUDO_TYPE_INVALID);
            }
        }
    }
    ludo_type_id signature = substitute(c, c->facts[decl].type, generics, bound);
    const ludo_type_id ambiguous = same_both_ways(c, signature);
    if (ambiguous != 0) {
        ludo_check_report_type(c, call, "bootstrap:check-ambiguous-fallible",
                               "this call makes the success and error types the same, so what it "
                               "returns is ambiguous",
                               ambiguous);
        return simple(LUDO_TYPE_INVALID);
    }
    if (!check_bound_places(c, call, args, decl, signature, bound)) {
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[call].instance = instantiate(c, decl, bound, count, signature);
    return type_at(c, signature)->inner;
}

/* ch2 6.7.1-6.7.2: members are signatures over the interface's own
   parameters, with no receiver. */
void ludo_check_interface(checker *c, ludo_node_id id, ludo_node_id body) {
    ludo_check_generic_params(c, child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS));
    for (ludo_node_id member = first(c, body); member != 0; member = next(c, member)) {
        if (child_of_kind(c, member, LUDO_AST_GENERIC_PARAMS) != 0) {
            c->facts[member].type = ludo_check_pending_named(
                c, member, "the generic function of an interface ",
                words_of(c, member)); /* a generic member: not in the program */
            continue;
        }
        ludo_check_signature(c, member);
    }
}

/* ch2 6.7.3: each member is discharged by the module-level fn of the same
   name whose signature is the member's with the arguments substituted. */
static void discharge(checker *c, ludo_node_id id, ludo_node_id constraint) {
    ludo_node_id interface = ludo_check_resolve_constraint(c, constraint);
    if (interface == 0) {
        return;
    }
    ludo_type_id args[MAX_CONSTRAINT_ARGS];
    size_t count = constraint_args(c, constraint, 0, NULL, args);
    if (satisfied(c, interface, args, count)) {
        ludo_check_report(c, constraint, "bootstrap:check-duplicate",
                          "this satisfaction is already declared", first(c, constraint));
        return;
    }
    ludo_node_id body = child_of_kind(c, interface, LUDO_AST_INTERFACE);
    ludo_node_id generics = child_of_kind(c, interface, LUDO_AST_GENERIC_PARAMS);
    size_t members = child_count(c, body);
    ludo_type_id *stored = ludo_arena_alloc(c->arena, (count + 1) * sizeof *stored);
    ludo_node_id *fns = ludo_arena_alloc(c->arena, (members + 1) * sizeof *fns);
    ludo_impl *grown = grow(c, c->impls, c->impl_count, &c->impl_capacity, sizeof *c->impls);
    if (stored == NULL || fns == NULL || grown == NULL) {
        c->exhausted = true;
        return;
    }
    c->impls = grown;
    memcpy(stored, args, count * sizeof *stored);
    size_t i = 0;
    bool complete = true;
    for (ludo_node_id member = first(c, body); member != 0; member = next(c, member), i++) {
        fns[i] = 0;
        if (soft(c, c->facts[member].type)) {
            complete = false;
            ludo_check_pending_use(c, member, c->facts[member].type);
            continue;
        }
        ludo_type_id want = substitute(c, c->facts[member].type, generics, args);
        ludo_node_id fn = ludo_check_lookup_in(c, id, member);
        if (kind_of(c, fn) != LUDO_AST_FN || child_of_kind(c, fn, LUDO_AST_GENERIC_PARAMS) != 0 ||
            c->facts[fn].type != want) {
            ludo_check_report(c, id, "bootstrap:check-unsatisfied",
                              "no module-level fn discharges this member with its signature",
                              member);
            complete = false;
            continue;
        }
        fns[i] = fn;
    }
    if (complete) {
        c->impls[c->impl_count++] = (ludo_impl){id, interface, stored, count, fns, members};
    }
}

void ludo_check_impl(checker *c, ludo_node_id id) {
    ludo_node_id target = first(c, id);
    c->generics = 0;
    ludo_type_id type = ludo_check_resolve_type(c, target);
    if (soft(c, type)) {
        return;
    }
    ludo_type_kind kind = tkind(c, type);
    if ((kind != LUDO_TYPE_STRUCT && kind != LUDO_TYPE_ENUM && kind != LUDO_TYPE_DISTINCT) ||
        type_at(c, type)->decl == 0 || scope_of(c, type_at(c, type)->decl) != scope_of(c, id)) {
        /* ch2 6.7.6: the impl lives with the type's declaration. */
        ludo_check_report(c, target, "bootstrap:check-orphan-impl",
                          "an impl names a type this module declares", at(c, target)->last_child);
        return;
    }
    for (ludo_node_id k = first(c, next(c, target)); k != 0; k = next(c, k)) {
        discharge(c, id, k);
    }
}
