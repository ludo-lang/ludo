/* Types as one instance of a generic has them. The checker reads a generic body once, in terms of
   its parameters (ch2 5.2), so an instance may need a type that the checker never made: the `?T`
   of a T that is an i32. */
#include "ludo_frontend.h"

#include <string.h>

static bool same_type(const ludo_type *a, const ludo_type *b) {
    return a->kind == b->kind && a->decl == b->decl && a->inner == b->inner &&
           a->error == b->error && a->param_count == b->param_count && a->marks == b->marks &&
           a->length == b->length && a->facade == b->facade && a->extern_class == b->extern_class &&
           (a->param_count == 0 ||
            memcmp(a->params, b->params, a->param_count * sizeof *a->params) == 0);
}

bool ludo_instance_types_open(ludo_instance_types *of, const ludo_checked_program *program,
                              ludo_arena *arena) {
    *of =
        (ludo_instance_types){.program = *program, .arena = arena, .capacity = program->type_count};
    of->types = ludo_arena_alloc(arena, program->type_count * sizeof *of->types);
    of->failed = of->types == NULL;
    if (!of->failed) {
        memcpy(of->types, program->types, program->type_count * sizeof *of->types);
        of->program.types = of->types;
    }
    return !of->failed;
}

/* Two types are the same when their ids are, so one that is there already keeps its id. */
static ludo_type_id intern(ludo_instance_types *of, ludo_type type) {
    const size_t count = of->program.type_count;
    for (size_t i = 1; i < count; i++) {
        if (same_type(&of->types[i], &type)) {
            return (ludo_type_id)i;
        }
    }
    ludo_type_id *params = type.param_count != 0
                               ? ludo_arena_alloc(of->arena, type.param_count * sizeof *params)
                               : NULL;
    ludo_type *types =
        ludo_arena_grow(of->arena, of->types, count, &of->capacity, sizeof *of->types);
    if (types == NULL || (type.param_count != 0 && params == NULL)) {
        of->failed = true;
        return LUDO_TYPE_ID_OF(LUDO_TYPE_INVALID);
    }
    if (params != NULL) {
        memcpy(params, type.params, type.param_count * sizeof *params);
        type.params = params;
    }
    of->types = types;
    of->program.types = types;
    types[count] = type;
    of->program.type_count = count + 1;
    return (ludo_type_id)count;
}

enum { PARAMS = 16 }; /* the most that the checker gives a function type or a group */

ludo_type_id ludo_instance_type(ludo_instance_types *of, ludo_type_id type, ludo_node_id generics,
                                const ludo_type_id *args) {
    const ludo_ast_node *nodes = of->program.ast.nodes;
    ludo_type made = of->types[type];
    if (args == NULL) {
        return type;
    }
    if (made.kind == LUDO_TYPE_PARAM) {
        size_t index = 0;
        for (ludo_node_id it = nodes[generics].first_child; it != 0; it = nodes[it].next_sibling) {
            if (it == made.decl) {
                return args[index];
            }
            index++;
        }
        return type;
    }
    /* A declared type names no parameter: the checker leaves a generic one pending. */
    if (made.decl != 0 || (made.inner == 0 && made.param_count == 0) || made.param_count > PARAMS) {
        return type;
    }
    ludo_type_id params[PARAMS];
    const ludo_type_id inner =
        made.inner != 0 ? ludo_instance_type(of, made.inner, generics, args) : 0;
    bool changed = inner != made.inner;
    for (size_t i = 0; i < made.param_count; i++) {
        params[i] = ludo_instance_type(of, made.params[i], generics, args);
        changed = changed || params[i] != made.params[i];
    }
    if (!changed) {
        return type;
    }
    made.inner = inner;
    made.params = made.param_count != 0 ? params : NULL;
    return intern(of, made);
}

const ludo_impl *ludo_instance_impl(ludo_instance_types *of, ludo_node_id constraint,
                                    ludo_node_id generics, const ludo_type_id *args) {
    const ludo_checked_program *program = &of->program;
    const ludo_ast_node *nodes = program->ast.nodes;
    ludo_type_id wanted[PARAMS];
    size_t count = 0;
    ludo_node_id written = nodes[constraint].first_child;
    while (written != 0 && nodes[written].kind != LUDO_AST_GENERIC_ARGS) {
        written = nodes[written].next_sibling;
    }
    for (ludo_node_id it = written != 0 ? nodes[written].first_child : 0; it != 0 && count < PARAMS;
         it = nodes[it].next_sibling) {
        wanted[count++] = ludo_instance_type(of, program->facts[it].type, generics, args);
    }
    for (size_t i = 0; i < program->impl_count; i++) {
        const ludo_impl *impl = &program->impls[i];
        if (impl->interface == program->facts[constraint].target && impl->arg_count == count &&
            (count == 0 || memcmp(impl->args, wanted, count * sizeof *wanted) == 0)) {
            return impl;
        }
    }
    return NULL;
}
