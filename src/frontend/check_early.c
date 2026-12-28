/* What top level reads that only a frame has: the input, and the render scale (ch6 6.8.2.1, 7.9.1).

   Top level runs before the first frame, so it reaches neither, and nor does a function that it
   reaches. It reaches what it names, called or not, because a function that is a value may be
   called where no check can follow it. This runs last, over what the checker published. */
#include "checker.h"

/* A function that top level reaches, with its type arguments where it is generic. */
typedef struct reached {
    ludo_node_id decl;
    const ludo_type_id *args;
    size_t arg_count;
    ludo_node_id from; /* where top level names what leads here, or 0 at top level itself */
} reached;

/* A generic that calls itself with ever larger types has no last instance. What is past this many
   is left to the engines, which stop at such a read. */
enum { INSTANCES_MAX = 4096 };

typedef struct walk {
    checker *c;
    const ludo_checked_program *program;
    ludo_instance_types instances;
    bool opened;
    bool *seen; /* per node: a function that is in the list, a default or a read that was met */
    reached *list;
    size_t count;
    size_t capacity;
    size_t instance_count;
    reached now; /* what is being read, or {0} for top level */
} walk;

static void add(walk *w, ludo_node_id decl, const ludo_type_id *args, size_t arg_count,
                ludo_node_id at_node) {
    reached *grown = grow(w->c, w->list, w->count, &w->capacity, sizeof *w->list);
    if (grown == NULL) {
        return;
    }
    w->list = grown;
    w->list[w->count++] =
        (reached){decl, args, arg_count, w->now.from != 0 ? w->now.from : at_node};
}

static ludo_node_id generics_of(const walk *w, ludo_node_id decl) {
    return child_of_kind(w->c, decl, LUDO_AST_GENERIC_PARAMS);
}

static bool instances_open(walk *w) {
    if (!w->opened) {
        w->opened = ludo_instance_types_open(&w->instances, w->program, w->c->arena);
        w->c->exhausted = w->c->exhausted || !w->opened;
    }
    return w->opened;
}

static bool instance_listed(const walk *w, ludo_node_id decl, const ludo_type_id *args,
                            size_t count) {
    for (size_t i = 0; i < w->count; i++) {
        if (w->list[i].decl == decl && w->list[i].arg_count == count &&
            memcmp(w->list[i].args, args, count * sizeof *args) == 0) {
            return true;
        }
    }
    return false;
}

static void reach_instance(walk *w, ludo_node_id id) {
    const ludo_instance *instance = &w->program->instances[w->c->facts[id].instance - 1];
    if (w->instance_count == INSTANCES_MAX || instance->arg_count == 0 || !instances_open(w)) {
        return;
    }
    ludo_type_id *args = ludo_arena_alloc(w->c->arena, instance->arg_count * sizeof *args);
    if (args == NULL) {
        w->c->exhausted = true;
        return;
    }
    for (size_t i = 0; i < instance->arg_count; i++) {
        args[i] = ludo_instance_type(&w->instances, instance->args[i], generics_of(w, w->now.decl),
                                     w->now.args);
    }
    w->c->exhausted = w->c->exhausted || w->instances.failed;
    if (!w->c->exhausted && !instance_listed(w, instance->decl, args, instance->arg_count)) {
        w->instance_count++;
        add(w, instance->decl, args, instance->arg_count, id);
    }
}

static void reach(walk *w, ludo_node_id decl, ludo_node_id at_node) {
    const ludo_ast_kind kind = kind_of(w->c, decl);
    /* A generic function is reached where its type arguments are known. */
    if ((kind == LUDO_AST_FN && generics_of(w, decl) == 0) || kind == LUDO_AST_CONST) {
        if (!w->seen[decl]) {
            w->seen[decl] = true;
            add(w, decl, NULL, 0, at_node);
        }
    }
}

/* ch2 5.5.1: the function that discharges a constraint's member for these type arguments. */
static void reach_member(walk *w, ludo_node_id id) {
    const ludo_node_fact *member = &w->c->facts[id];
    if (w->now.args == NULL || !instances_open(w)) {
        return;
    }
    const ludo_impl *impl =
        ludo_instance_impl(&w->instances, member->target, generics_of(w, w->now.decl), w->now.args);
    w->c->exhausted = w->c->exhausted || w->instances.failed;
    if (impl != NULL && member->index < impl->member_count) {
        reach(w, impl->discharge[member->index], id);
    }
}

static bool needs_a_frame(uint32_t call) {
    return call == LUDO_FACADE_DIRECTION || call == LUDO_FACADE_BUTTON_DOWN ||
           call == LUDO_FACADE_BUTTON_PRESSED || call == LUDO_FACADE_BUTTON_RELEASED ||
           call == LUDO_FACADE_KEY_DOWN || call == LUDO_FACADE_KEY_PRESSED ||
           call == LUDO_FACADE_KEY_RELEASED || call == LUDO_FACADE_LAST_SOURCE ||
           call == LUDO_FACADE_POINTER_POSITION || call == LUDO_FACADE_POINTER_OVER ||
           call == LUDO_FACADE_POINTER_DOWN || call == LUDO_FACADE_POINTER_PRESSED ||
           call == LUDO_FACADE_POINTER_RELEASED || call == LUDO_FACADE_SCROLL ||
           call == LUDO_FACADE_POINTER_MOTION || call == LUDO_FACADE_CURSOR_VISIBLE ||
           call == LUDO_FACADE_POINTER_LOCKED || call == LUDO_FACADE_RENDER_SCALE;
}

static void report_read(walk *w, ludo_node_id callee) {
    checker *c = w->c;
    if (w->seen[callee]) {
        return;
    }
    w->seen[callee] = true;
    ludo_check_report(c, callee, "bootstrap:check-before-frame",
                      "top level runs before the first frame, and this is read in a frame", callee);
    if (w->now.from != 0) {
        ludo_check_also(c, w->now.from, "top level reaches it from here");
    }
}

static void read_node(walk *w, ludo_node_id id) {
    checker *c = w->c;
    const ludo_node_fact fact = c->facts[id];
    if (c->exhausted) {
        return;
    }
    if (fact.instance != 0) {
        reach_instance(w, id);
    }
    if (fact.ref == LUDO_REF_DECL) {
        reach(w, fact.target, id);
    } else if (fact.ref == LUDO_REF_MEMBER) {
        reach_member(w, id);
    } else if (fact.ref == LUDO_REF_FACADE && needs_a_frame(fact.index)) {
        report_read(w, id);
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        read_node(w, it);
    }
    /* ch3 5.7: a field that the literal leaves out is its default, evaluated here. */
    for (ludo_node_id field = kind_of(c, id) == LUDO_AST_AGGREGATE ? ludo_check_fields_built(c, id)
                                                                   : 0;
         field != 0; field = next(c, field)) {
        const ludo_node_id value = ludo_check_default_taken(c, id, field);
        if (value != 0 && !w->seen[value]) {
            const ludo_node_id from = w->now.from;
            w->seen[value] = true;
            w->now.from = from != 0 ? from : id;
            read_node(w, value);
            w->now.from = from;
        }
    }
}

void ludo_check_before_the_frame(checker *c, const ludo_checked_program *program) {
    const ludo_module *entry = &c->program->modules[c->program->module_count - 1];
    walk w = {.c = c, .program = program};
    w.seen = ludo_arena_alloc(c->arena, c->ast->count * sizeof *w.seen);
    if (w.seen == NULL) {
        c->exhausted = true;
        return;
    }
    memset(w.seen, 0, c->ast->count * sizeof *w.seen);
    for (ludo_node_id it = first(c, entry->base + entry->file->ast.root); it != 0;
         it = next(c, it)) {
        if (kind_of(c, it) == LUDO_AST_PERSIST || ludo_check_is_statement(kind_of(c, it))) {
            c->decl = it;
            read_node(&w, it);
        }
    }
    for (size_t i = 0; i < w.count && !c->exhausted; i++) {
        w.now = w.list[i];
        c->decl = w.now.decl;
        for (ludo_node_id it = first(c, w.now.decl); it != 0; it = next(c, it)) {
            read_node(&w, it);
        }
    }
}
