/* The checker, built in the six bands of #129, which cover the reference
   program whole (#143 to #148).

   Two passes over the program's modules. The first collects every top-level
   name and resolves every signature, so a body may name a declaration written
   after it (ch4 7.3's flat mapping, order-independent top level). The second
   checks each body against those signatures. A name is looked up in the module
   it is written in, or through a `use` in the module that names (ch4 4, 5).

   A construct no band covers yields LUDO_TYPE_PENDING. PENDING satisfies every
   check silently and marks its declaration PENDING, so an error here is always
   about a construct this checker claims to understand. */
#include "checker.h"

/* ch4 4.4: one use binds one name. Reports a use that resolves to nothing. */
static void collect_use(checker *c, const ludo_session *session, const ludo_module *module,
                        ludo_node_id id) {
    resolved_use use = ludo_resolve_use(session, module->file, id - module->base);
    words key = words_of(c, id);
    if (key.length > 2) { /* but of `""`, the entity is what was written */
        key = (words){key.text + 1, key.length - 2};
    }
    if (use.status == USE_NO_LIBRARY) {
        /* ch4 7.2, 7.8: no second place to look, and no guess at the name. */
        ludo_check_report_text(c, id, "bootstrap:check-unknown-library",
                               "the mapping has no library of this name", key, key);
    } else if (use.status == USE_NO_FILE) {
        ludo_check_report_text(c, id, "bootstrap:check-unknown-file", "no file is at this path",
                               key, key); /* ch4 3.5 */
    } else if (use.status == USE_NO_EXTENSION) {
        ludo_check_report_text(c, id, "bootstrap:check-path-form",
                               "a path names a file with its `.ludo` extension", key, key);
    } else if (use.status == USE_BAD_STEM) {
        ludo_check_report_text(c, id, "bootstrap:check-path-form",
                               "the file's stem is not an identifier, so it cannot be bound", key,
                               key);
    } else if (use.status == USE_CROSSES_LIBRARY) {
        ludo_check_report_text(c, id, "bootstrap:check-library-boundary",
                               "a path stays inside its library: reach a library by its name", key,
                               key); /* ch4 3.2 */
    }
    if (use.length == 0) {
        return;
    }
    ludo_node_id target = 0;
    if (use.status == USE_RESOLVED) {
        const ludo_module *named_module =
            &c->program->modules[c->program->module_of_file[use.target->id] - 1];
        target = named_module->base + use.target->ast.root;
        c->facts[id].ref = LUDO_REF_MODULE;
        c->facts[id].target = target;
    }
    char *name = ludo_arena_alloc(c->arena, use.length);
    ludo_binding *grown =
        grow(c, c->bindings, c->binding_count, &c->binding_capacity, sizeof *c->bindings);
    if (name == NULL || grown == NULL) {
        c->exhausted = true;
        return;
    }
    for (size_t i = 0; i < use.length; i++) {
        name[i] = use.name[i] == '-' ? '_' : use.name[i]; /* an unresolved key (ch4 7.2.1) */
    }
    c->bindings = grown;
    c->bindings[c->binding_count++] = (ludo_binding){name, use.length, target};
}

/* What each name of the module is, uses first: a declaration that takes a
   module's name is the duplicate, wherever the `use` line is. */
static void collect(checker *c, const ludo_session *session, size_t index) {
    const ludo_module *module = &c->program->modules[index];
    module_scope *scope = &c->scopes[index];
    ludo_node_id root = module->base + module->file->ast.root;
    scope->explicit_module = child_of_kind(c, root, LUDO_AST_EXPLICIT) != 0;
    scope->first_binding = scope->binding_end = c->binding_count;
    scope->first_decl = scope->decl_end = c->decl_count;
    for (ludo_node_id it = first(c, root); it != 0 && !c->exhausted; it = next(c, it)) {
        if (kind_of(c, it) != LUDO_AST_USE) {
            continue;
        }
        collect_use(c, session, module, it);
        if (c->binding_count == scope->binding_end) {
            continue;
        }
        const ludo_binding *last = &c->bindings[c->binding_count - 1];
        for (size_t i = scope->first_binding; i < scope->binding_end; i++) {
            if (c->bindings[i].length == last->length &&
                memcmp(c->bindings[i].name, last->name, last->length) == 0) {
                ludo_check_report_text(
                    c, it, "bootstrap:check-duplicate", "this name is already declared",
                    (words){last->name, last->length}, (words){last->name, last->length});
                c->binding_count--;
                break;
            }
        }
        scope->binding_end = c->binding_count;
    }
    for (ludo_node_id it = first(c, root); it != 0 && !c->exhausted; it = next(c, it)) {
        if (!ludo_check_declares_name(kind_of(c, it))) {
            continue;
        }
        size_t length = 0;
        const char *text = text_of(c, it, &length);
        bool bound = false;
        for (size_t i = scope->first_binding; i < scope->binding_end && length != 0; i++) {
            bound = bound || (c->bindings[i].length == length &&
                              memcmp(c->bindings[i].name, text, length) == 0);
        }
        if (bound || ludo_check_lookup_decl(c, it) != 0) {
            ludo_check_report(c, it, "bootstrap:check-duplicate", "this name is already declared",
                              it);
            continue;
        }
        ludo_node_id *grown = grow(c, c->decls, c->decl_count, &c->decl_capacity, sizeof *c->decls);
        if (grown == NULL) {
            return;
        }
        c->decls = grown;
        c->decls[c->decl_count++] = it;
        scope->decl_end = c->decl_count;
    }
}

static void collect_types(checker *c) {
    /* Nominal types exist before any signature names them, in any order. A
       distinct's base is resolved by the signature pass that follows. */
    for (size_t i = 0; i < c->decl_count; i++) {
        ludo_node_id decl = c->decls[i];
        if (kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
            c->pending = false;
            c->facts[decl].type = ludo_check_nominal(c, decl);
            c->facts[decl].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
        }
    }
}

/* ch2 10.6.0a: every enum a signature names after `rescue`. A fallible type
   inside a block is a local's annotation, not a signature. */
static void find_error_sets(checker *c, ludo_node_id id, bool in_block) {
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        ludo_ast_kind kind = kind_of(c, it);
        ludo_node_id set = kind == LUDO_AST_FALLIBLE_TYPE ? next(c, first(c, it)) : 0;
        ludo_node_id head = first(c, set);
        ludo_node_id name = head != 0 ? next(c, head) : 0;
        if (!in_block && kind_of(c, set) == LUDO_AST_NAMED_TYPE &&
            (is_root(c, head) || (name == 0 && ludo_check_lookup_decl(c, head) == 0 &&
                                  ludo_check_find_facade_type(c, NULL, 0, head) != 0))) {
            scope_of(c, id)->prelude_error_set = true;
        }
        if (!in_block && kind_of(c, set) == LUDO_AST_NAMED_TYPE &&
            kind_of(c, head) == LUDO_AST_IDENT && (name == 0 || next(c, name) == 0)) {
            ludo_node_id decl = name == 0 ? ludo_check_lookup_decl(c, head)
                                          : ludo_check_find_qualified(c, head, name);
            module_scope *scope = scope_of(c, id);
            if (kind_of(c, decl) == LUDO_AST_TYPE_DECL &&
                tkind(c, c->facts[decl].type) == LUDO_TYPE_ENUM) {
                if (scope->error_set == 0) {
                    scope->error_set = decl;
                } else if (decl != scope->error_set && scope->second_error_set == 0) {
                    scope->second_error_set = decl;
                }
            }
        }
        find_error_sets(c, it, in_block || kind == LUDO_AST_BLOCK);
    }
}

/* A distinct's inner was not known when collect interned it. */
static void settle_distinct(checker *c) {
    for (size_t i = 0; i < c->decl_count; i++) {
        ludo_node_id decl = c->decls[i];
        ludo_type_id type = c->facts[decl].type;
        if (kind_of(c, decl) == LUDO_AST_TYPE_DECL && tkind(c, type) == LUDO_TYPE_DISTINCT) {
            ludo_node_id body = 0;
            for (ludo_node_id it = first(c, decl); it != 0; it = next(c, it)) {
                body = it;
            }
            c->types[type].inner = c->facts[first(c, body)].type;
        }
    }
}

static void run_pass(checker *c, pass which) {
    for (size_t m = 0; m < c->program->module_count; m++) {
        const ludo_module *module = &c->program->modules[m];
        for (ludo_node_id it = first(c, module->base + module->file->ast.root);
             it != 0 && !c->exhausted; it = next(c, it)) {
            if (which < PASS_SIGNATURES || c->facts[it].state != LUDO_CHECK_NOT_A_DECLARATION) {
                ludo_check_decl(c, it, which);
            }
        }
    }
}

static bool take_parse_diagnostics(checker *c) {
    for (size_t m = 0; m < c->program->module_count; m++) {
        const ludo_parsed_file *file = c->program->modules[m].file;
        for (size_t i = 0; i < file->diagnostic_count; i++) {
            ludo_diagnostic *grown = grow(c, c->diagnostics, c->diagnostic_count,
                                          &c->diagnostic_capacity, sizeof *c->diagnostics);
            if (grown == NULL) {
                return false;
            }
            c->diagnostics = grown;
            c->diagnostics[c->diagnostic_count++] = file->diagnostics[i];
        }
    }
    return true;
}

ludo_frontend_status ludo_check_program(ludo_session *session, const ludo_parsed_file *entry,
                                        const ludo_checked_program **out) {
    *out = NULL;
    ludo_arena *arena = &session->check_arena;
    ludo_checked_program *checked = ludo_arena_alloc(arena, sizeof *checked);
    if (checked == NULL || !ludo_link_program(session, entry, checked)) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    checker c = {.arena = arena, .session = session, .program = checked, .ast = &checked->ast};
    size_t nodes = checked->ast.count;
    c.facts = nodes <= SIZE_MAX / sizeof *c.facts
                  ? ludo_arena_alloc(c.arena, nodes * sizeof *c.facts)
                  : NULL;
    c.scopes = ludo_arena_alloc(c.arena, checked->module_count * sizeof *c.scopes);
    c.chain = ludo_arena_alloc(c.arena, nodes * sizeof *c.chain);
    c.nested = ludo_arena_alloc(c.arena, nodes * sizeof *c.nested);
    c.types = ludo_arena_alloc(c.arena, 64 * sizeof *c.types);
    c.constants = ludo_arena_alloc(c.arena, nodes * sizeof *c.constants);
    c.demands = ludo_arena_alloc(c.arena, nodes * sizeof *c.demands);
    c.settled = ludo_arena_alloc(c.arena, nodes * sizeof *c.settled);
    if (c.facts == NULL || c.scopes == NULL || c.chain == NULL || c.nested == NULL ||
        c.types == NULL || c.constants == NULL || c.demands == NULL || c.settled == NULL) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    memset(c.facts, 0, nodes * sizeof *c.facts);
    memset(c.scopes, 0, checked->module_count * sizeof *c.scopes);
    memset(c.chain, 0, nodes * sizeof *c.chain);
    memset(c.nested, 0, nodes * sizeof *c.nested);
    memset(c.settled, 0, nodes * sizeof *c.settled);
    memset(c.constants, 0, nodes * sizeof *c.constants);
    memset(c.demands, 0, nodes * sizeof *c.demands);
    c.type_capacity = 64;
    for (size_t i = 0; i < LUDO_TYPE_FIXED_COUNT; i++) {
        c.types[i] = (ludo_type){.kind = (ludo_type_kind)i};
    }
    c.type_count = LUDO_TYPE_FIXED_COUNT;
    if (!take_parse_diagnostics(&c)) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }

    for (size_t m = 0; m < checked->module_count; m++) {
        collect(&c, session, m);
    }
    collect_types(&c);
    for (size_t m = 0; m < checked->module_count && !c.exhausted; m++) {
        find_error_sets(&c, checked->modules[m].base + checked->modules[m].file->ast.root, false);
    }
    run_pass(&c, PASS_DISTINCTS);
    settle_distinct(&c);
    c.demanding = true;
    run_pass(&c, PASS_CONSTANTS);
    run_pass(&c, PASS_TYPES);
    if (!c.exhausted) {
        ludo_check_cycles(&c, LUDO_AST_TYPE_DECL);
    }
    run_pass(&c, PASS_SIGNATURES);
    run_pass(&c, PASS_IMPLS);
    run_pass(&c, PASS_BODIES);
    if (!c.exhausted) {
        ludo_check_top_level(&c);
    }
    if (!c.exhausted) {
        ludo_check_cycles(&c, LUDO_AST_CONST);
    }
    if (c.exhausted) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    const module_scope *own = &c.scopes[checked->module_count - 1];
    checked->bindings = c.binding_count != 0 ? c.bindings + own->first_binding : NULL;
    checked->binding_count = own->binding_end - own->first_binding;
    checked->types = c.types;
    checked->type_count = c.type_count;
    checked->facts = c.facts;
    checked->instances = c.instances;
    checked->instance_count = c.instance_count;
    checked->impls = c.impls;
    checked->impl_count = c.impl_count;
    checked->diagnostics = c.diagnostics;
    checked->diagnostic_count = c.diagnostic_count;
    *out = checked;
    return LUDO_FRONTEND_OK;
}
