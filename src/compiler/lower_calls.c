/* Calls. Arguments are evaluated left to right, a method's receiver first (ch2 13.1). */
#include "lower.h"

/* The most a call passes, an aggregate result's address included. */
enum { ARGUMENTS = 64 };

/* A view, or a value that may hold one. */
static bool carries_view(lowering *l, ludo_type_id type) {
    const ludo_type *t = ludo_lower_shape(l, type);
    if (t->kind == LUDO_TYPE_GROUP) {
        size_t i = 0;
        while (i < t->param_count && !carries_view(l, ludo_lower_concrete(l, t->params[i]))) {
            i++;
        }
        return i < t->param_count;
    }
    while (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE) {
        t = ludo_lower_shape(l, ludo_lower_concrete(l, t->inner));
    }
    return t->kind == LUDO_TYPE_VIEW || t->kind == LUDO_TYPE_CHARS ||
           (t->kind == LUDO_TYPE_FACADE && t->facade == LUDO_FACADE_TEXT_DESC);
}

/* An argument is a copy, and a `!` one is the caller's place (ch1 7.10): of a view, the view's own.
   is_lent: the call returns a view that derives from it (ch3 6.5), so it is read where it is. */
static ir_temp argument(lowering *l, ludo_node_id it, ludo_type_id want, bool is_marked,
                        bool is_lent) {
    const layout of = ludo_lower_layout(l, want, it);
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

/* What is called: a declared function, for a set of types when it is generic, or the function
   that a value is. */
typedef struct called {
    ludo_node_id decl; /* or 0, with */
    ir_temp address;
    const ludo_type_id *type_args;
    size_t type_arg_count;
    ludo_type_id type; /* the function's, which is in terms of its own generics */
} called;

/* ch2 5.3: each set of types is a function of its own. A generic that calls itself with a type
   made of its own has no last one, and this is where it stops. */
enum { INSTANCES = 1000 };

static bool is_endless(const lowering *l, ludo_node_id decl) {
    size_t count = 0;
    for (size_t i = 0; i < l->wanted_count; i++) {
        count += l->wanted[i].decl == decl ? 1 : 0;
    }
    return count > INSTANCES;
}

static ludo_type_id called_type(lowering *l, const called *it) {
    if (it->type_args == NULL) {
        return it->type;
    }
    lowered_function callee = {.generics = ludo_lower_child(l, it->decl, LUDO_AST_GENERIC_PARAMS),
                               .type_args = it->type_args};
    lowered_function *const caller = l->fn;
    l->fn = &callee;
    const ludo_type_id type = ludo_lower_concrete(l, it->type);
    l->fn = caller;
    return type;
}

static ir_temp call_function(lowering *l, ludo_node_id id, const called *it, ir_address to) {
    const ludo_type *fn = ludo_lower_shape(l, called_type(l, it));
    const ludo_type_id yields = ludo_lower_type_of(l, id);
    const layout result = ludo_lower_layout(l, yields, id);
    ir_temp *args = ludo_arena_alloc(l->arena, ARGUMENTS * sizeof *args);
    size_t count = 0;
    if (args == NULL) {
        l->no_memory = true;
        return 0;
    }
    if (result.scalar == IR_NONE && result.size != 0) {
        args[count++] = ludo_lower_address_of(l, to);
    }
    const bool lends = carries_view(l, yields); /* the first argument */
    size_t i = 0;
    for (ludo_node_id arg = ludo_lower_first_argument(l, id); arg != 0 && i < fn->param_count;
         arg = ludo_lower_next_argument(l, id, arg), i++) {
        if (count == ARGUMENTS) {
            return ludo_lower_refuse(l, id, "a call with more than 64 arguments");
        }
        const bool is_marked = i < 32 && (fn->marks >> i & 1u) != 0;
        args[count++] = argument(l, arg, fn->params[i], is_marked, lends && i == 0);
    }
    if (it->type_arg_count != 0 && is_endless(l, it->decl)) {
        return ludo_lower_refuse(l, id, "a generic function that calls itself with ever new types");
    }
    return ludo_lower_emit(
        l, (ir_instruction){.op = it->decl != 0 ? IR_CALL : IR_CALL_AT,
                            .type = result.scalar,
                            .a = it->address,
                            .bits = it->decl != 0 ? ludo_lower_want(l, it->decl, it->type_args,
                                                                    it->type_arg_count)
                                                  : 0,
                            .args = args,
                            .arg_count = count});
}

static ir_temp call_declared(lowering *l, ludo_node_id id, ludo_node_id decl, ir_address to) {
    called it = {.decl = decl, .type = l->facts[decl].type};
    it.type_args = type_arguments(l, id, &it.type_arg_count);
    return call_function(l, id, &it, to);
}

/* ch2 5.5.1, 6.3: a constraint's member is the function that discharges it for these types, and is
   called as one that is named. */
static ir_temp call_member(lowering *l, ludo_node_id id, const ludo_node_fact *member,
                           ir_address to) {
    const ludo_impl *impl =
        ludo_instance_impl(&l->instances, member->target, l->fn->generics, l->fn->type_args);
    l->no_memory = l->no_memory || l->instances.failed;
    return impl != NULL && member->index < impl->member_count
               ? call_declared(l, id, impl->discharge[member->index], to)
               : ludo_lower_refuse_node(l, id);
}

/* ch2 7.1. The value is read before the arguments are evaluated. */
static ir_temp call_value(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id callee = ludo_lower_first(l, id);
    const ir_temp address = ludo_lower_scalar(l, callee);
    const called it = {.type = ludo_lower_type_of(l, callee), .address = address};
    return call_function(l, id, &it, to);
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
    if (fact->ref == LUDO_REF_LIST_METHOD) {
        return ludo_lower_list_method(l, id, to);
    }
    if (fact->ref == LUDO_REF_TEXT_METHOD) {
        return ludo_lower_text_method(l, id);
    }
    if (fact->ref == LUDO_REF_LIST_FROM) {
        ludo_lower_list_from(l, id, to);
        return 0;
    }
    if (fact->ref == LUDO_REF_FORMAT) {
        ludo_lower_format(l, id, to);
        return 0;
    }
    if (fact->ref == LUDO_REF_CHARS) {
        ludo_lower_chars(l, id, to);
        return 0;
    }
    if (fact->ref == LUDO_REF_VARIANT) {
        return ludo_lower_variant(l, id, to);
    }
    if (fact->ref == LUDO_REF_DECL && ludo_lower_kind(l, fact->target) == LUDO_AST_FN) {
        return call_declared(l, id, fact->target, to);
    }
    if (fact->ref == LUDO_REF_MEMBER) {
        return call_member(l, id, fact, to);
    }
    if (ludo_lower_shape(l, fact->type)->kind == LUDO_TYPE_FN) {
        return call_value(l, id, to);
    }
    return ludo_lower_refuse_node(l, id);
}
