/* Calls. Arguments are evaluated left to right, a method's receiver first (ch2 13.1). */
#include "lower.h"

/* The most a call passes, an aggregate result's address included. */
enum { ARGUMENTS = 64 };

/* A view, or a value that may hold one. */
static bool carries_view(const lowering *l, ludo_type_id type) {
    const ludo_type *t = &l->program->types[type];
    if (t->kind == LUDO_TYPE_GROUP) {
        size_t i = 0;
        while (i < t->param_count && !carries_view(l, ludo_lower_concrete(l, t->params[i]))) {
            i++;
        }
        return i < t->param_count;
    }
    while (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE) {
        t = &l->program->types[ludo_lower_concrete(l, t->inner)];
    }
    return t->kind == LUDO_TYPE_VIEW || t->kind == LUDO_TYPE_CHARS ||
           (t->kind == LUDO_TYPE_FACADE && t->facade == LUDO_FACADE_TEXT_DESC);
}

/* An argument is a copy, and a `!` one is the caller's place (ch1 7.10): of a view, the view's own.
   is_lent: the call returns a view that derives from it (ch3 6.5), so it is read where it is. */
static ir_temp argument(lowering *l, ludo_node_id it, ludo_node_id param, ludo_type_id want,
                        bool is_lent) {
    const layout of = ludo_lower_layout(l, want, it);
    const bool is_marked = ludo_lower_kind(l, ludo_lower_first(l, param)) == LUDO_AST_MUTABLE_TYPE;
    if ((is_marked && ludo_lower_base(l, want)->kind != LUDO_TYPE_VIEW) ||
        (is_lent && of.scalar == IR_NONE && !carries_view(l, want))) {
        return ludo_lower_address_of(l, ludo_lower_place(l, it));
    }
    if (of.scalar != IR_NONE) {
        return ludo_lower_as(l, it, want, (ir_address){0});
    }
    const ir_address copy = ludo_lower_slot(l, of);
    ludo_lower_into(l, it, want, copy);
    return ludo_lower_address_of(l, copy);
}

/* A generic call's type arguments, as this function's own instance has them. */
static const ludo_type_id *type_arguments(lowering *l, ludo_node_id call, size_t *count) {
    *count = 0;
    if (l->facts[call].instance == 0) {
        return NULL;
    }
    const ludo_instance *instance = &l->program->instances[l->facts[call].instance - 1];
    ludo_type_id *made = ludo_arena_alloc(l->arena, (instance->arg_count + 1) * sizeof *made);
    if (made == NULL) {
        l->no_memory = true;
        return NULL;
    }
    for (size_t i = 0; i < instance->arg_count; i++) {
        made[i] = ludo_lower_concrete(l, instance->args[i]);
    }
    *count = instance->arg_count;
    return made;
}

static ir_temp call_function(lowering *l, ludo_node_id id, ludo_node_id decl, ir_address to) {
    size_t type_count = 0;
    const ludo_type_id *types = type_arguments(l, id, &type_count);
    const layout result = ludo_lower_layout(l, ludo_lower_type_of(l, id), id);
    /* A parameter's type is in terms of the callee's generics. */
    lowered_function callee = {.generics = ludo_lower_child(l, decl, LUDO_AST_GENERIC_PARAMS),
                               .type_args = types};
    ir_temp *args = ludo_arena_alloc(l->arena, ARGUMENTS * sizeof *args);
    size_t count = 0;
    if (args == NULL) {
        l->no_memory = true;
        return 0;
    }
    if (result.scalar == IR_NONE && result.size != 0) {
        args[count++] = ludo_lower_address_of(l, to);
    }
    ludo_node_id param = ludo_lower_first(l, ludo_lower_child(l, decl, LUDO_AST_PARAMS));
    bool lends = carries_view(l, ludo_lower_type_of(l, id)); /* the first argument */
    for (ludo_node_id it = ludo_lower_first_argument(l, id); it != 0 && param != 0;
         it = ludo_lower_next_argument(l, id, it), param = ludo_lower_next(l, param)) {
        lowered_function *const caller = l->fn;
        l->fn = &callee;
        const ludo_type_id want = ludo_lower_type_of(l, param);
        l->fn = caller;
        if (count == ARGUMENTS) {
            return ludo_lower_refuse(l, id, "a call with this many arguments");
        }
        args[count++] = argument(l, it, param, want, lends);
        lends = false;
    }
    return ludo_lower_emit(l, (ir_instruction){.op = IR_CALL,
                                               .type = result.scalar,
                                               .bits = ludo_lower_want(l, decl, types, type_count),
                                               .args = args,
                                               .arg_count = count});
}

/* $.vec2(x, y) and $.ivec2(x, y) (ch6 3.5, 12.3). of is what a component is. */
static ir_temp make_pair(lowering *l, ludo_node_id id, ir_type of, ir_address to) {
    const ludo_node_id x = ludo_lower_first_argument(l, id);
    const ludo_node_id y = ludo_lower_next_argument(l, id, x);
    ir_temp parts[2];
    parts[0] = ludo_lower_scalar(l, x);
    parts[1] = ludo_lower_scalar(l, y);
    for (uint32_t i = 0; i < 2; i++) {
        (void)ludo_lower_emit(
            l, (ir_instruction){
                   .op = IR_STORE, .type = of, .at = ludo_ir_offset(to, 4 * i), .a = parts[i]});
    }
    return 0;
}

/* ch6 12.2. Both arguments are evaluated before the condition is looked at. The report reads
   a literal message off the program, so that a check that holds costs a jump. */
static ir_temp declare_bug(lowering *l, ludo_node_id id) {
    const bool asserts = l->facts[ludo_lower_first(l, id)].ref == LUDO_REF_ASSERT;
    const ludo_node_id first = ludo_lower_first_argument(l, id);
    const ludo_node_id message = asserts ? ludo_lower_next_argument(l, id, first) : first;
    ir_fault fault = {.kind = asserts ? LUDO_FAULT_ASSERT : LUDO_FAULT_PANIC,
                      .node = asserts ? first : id};
    const ir_temp holds = asserts ? ludo_lower_scalar(l, first) : 0;
    ir_temp text = 0;
    if (ludo_lower_kind(l, message) == LUDO_AST_LITERAL) {
        fault.message = message;
    } else {
        const ir_address at = ludo_lower_slot(l, ludo_lower_view_layout());
        ludo_lower_view(l, message, at);
        text = ludo_lower_address_of(l, at);
        fault.has_text = true;
    }
    ludo_lower_jump(l, asserts ? IR_JUMP_UNLESS : IR_JUMP, holds,
                    ludo_lower_fault(l, &fault, &text));
    return 0;
}

ir_temp ludo_lower_call(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id callee = ludo_lower_first(l, id);
    const ludo_node_fact *fact = &l->facts[callee];
    if (fact->ref == LUDO_REF_FACADE) {
        return ludo_lower_facade_call(l, id, to);
    }
    if (fact->ref == LUDO_REF_ASSERT || fact->ref == LUDO_REF_PANIC) {
        return declare_bug(l, id);
    }
    if (fact->ref == LUDO_REF_VEC2_NEW || fact->ref == LUDO_REF_IVEC2_NEW) {
        return make_pair(l, id, fact->ref == LUDO_REF_VEC2_NEW ? IR_F32 : IR_I32, to);
    }
    if (fact->ref == LUDO_REF_VARIANT) {
        return ludo_lower_variant(l, id, to);
    }
    if (fact->ref == LUDO_REF_DECL && ludo_lower_kind(l, fact->target) == LUDO_AST_FN) {
        return call_function(l, id, fact->target, to);
    }
    return ludo_lower_refuse_node(l, id);
}
