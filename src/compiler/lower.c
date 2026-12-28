#include "lower.h"

/* ---- Adding to the list ----------------------------------------------------------------- */

static void *grown(lowering *l, void *items, size_t count, size_t *capacity, size_t size) {
    void *made = ludo_arena_grow(l->arena, items, count, capacity, size);
    l->no_memory = l->no_memory || made == NULL;
    return made;
}

ir_temp ludo_lower_emit(lowering *l, ir_instruction it) {
    ir_temp result = 0;
    it.node = l->node;
    if (!l->no_memory && !ludo_ir_emit(l->arena, l->fn->ir, it, &result)) {
        l->no_memory = true;
    }
    return result;
}

ir_temp ludo_lower_load(lowering *l, ir_type type, ir_address at) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_LOAD, .type = type, .at = at});
}

void ludo_lower_store(lowering *l, ir_type type, ir_address at, ir_temp value) {
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_STORE, .type = type, .at = at, .a = value});
}

ir_temp ludo_lower_const(lowering *l, ir_type type, uint64_t bits) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_CONST, .type = type, .bits = bits});
}

ir_temp ludo_lower_address_of(lowering *l, ir_address at) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_ADDRESS_OF, .at = at});
}

ir_label ludo_lower_label(lowering *l) { return ++l->fn->ir->label_count; }

void ludo_lower_place_label(lowering *l, ir_label label) {
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_LABEL, .label = label});
}

void ludo_lower_jump(lowering *l, ir_op op, ir_temp condition, ir_label label) {
    (void)ludo_lower_emit(l, (ir_instruction){.op = op, .a = condition, .label = label});
}

static ir_temp call_with(lowering *l, ir_op op, size_t which, ir_type result, const ir_temp *args,
                         size_t count) {
    ir_temp *kept = ludo_arena_alloc(l->arena, (count + 1) * sizeof *kept);
    if (kept == NULL) {
        l->no_memory = true;
        return 0;
    }
    if (count != 0) {
        memcpy(kept, args, count * sizeof *kept);
    }
    return ludo_lower_emit(
        l, (ir_instruction){
               .op = op, .type = result, .bits = which, .args = kept, .arg_count = count});
}

ir_temp ludo_lower_support(lowering *l, support_which which, ir_type result, const ir_temp *args,
                           size_t count) {
    return call_with(l, IR_SUPPORT, which, result, args, count);
}

ir_address ludo_lower_slot(lowering *l, layout of) {
    ir_function *fn = l->fn->ir;
    ir_slot *slots = grown(l, fn->slots, fn->slot_count, &fn->slot_capacity, sizeof *slots);
    if (slots == NULL) {
        return (ir_address){0};
    }
    fn->slots = slots;
    slots[fn->slot_count] = (ir_slot){.size = of.size, .align = of.align};
    return (ir_address){.base = IR_AT_SLOT, .which = (uint32_t)fn->slot_count++};
}

/* ---- Faults ----------------------------------------------------------------------------- */

static size_t argument_count(const ir_fault *fault) {
    return fault->value_count + (fault->has_text ? 1 : 0);
}

ir_label ludo_lower_fault(lowering *l, const ir_fault *fault, const ir_temp *values) {
    ir_program *out = l->out;
    lowered_function *fn = l->fn;
    ir_fault *faults =
        grown(l, out->faults, out->fault_count, &out->fault_capacity, sizeof *faults);
    cold_fault *cold = grown(l, fn->faults, fn->fault_count, &fn->fault_capacity, sizeof *cold);
    if (faults == NULL || cold == NULL) {
        return 0;
    }
    out->faults = faults;
    fn->faults = cold;
    cold_fault *made = &cold[fn->fault_count++];
    *made = (cold_fault){.label = ludo_lower_label(l), .fault = (uint32_t)out->fault_count};
    for (size_t i = 0; i < argument_count(fault); i++) {
        made->values[i] = values[i];
    }
    faults[out->fault_count++] = *fault;
    return made->label;
}

static void emit_faults(lowering *l) {
    for (size_t i = 0; i < l->fn->fault_count; i++) {
        const cold_fault *it = &l->fn->faults[i];
        const ir_fault *fault = &l->out->faults[it->fault];
        ir_temp args[1 + FAULT_VALUE_MAX];
        l->node = fault->node;
        ludo_lower_place_label(l, it->label);
        args[0] = ludo_lower_const(l, IR_U32, it->fault);
        memcpy(&args[1], it->values, sizeof it->values);
        (void)ludo_lower_support(l, SUPPORT_FAULT, IR_NONE, args, 1 + argument_count(fault));
    }
}

/* ---- Functions -------------------------------------------------------------------------- */

static ir_function *add_function(lowering *l, size_t *index) {
    ir_program *out = l->out;
    ir_function **functions =
        grown(l, out->functions, out->function_count, &out->function_capacity, sizeof *functions);
    ir_function *made = ludo_arena_alloc(l->arena, sizeof *made);
    *index = 0;
    if (functions == NULL || made == NULL) {
        l->no_memory = true;
        return NULL;
    }
    out->functions = functions;
    *made = (ir_function){.name = ""};
    *index = out->function_count++;
    functions[*index] = made;
    return made;
}

/* `before`, and the name of the node with it when it is not 0. */
static const char *function_name(lowering *l, const char *before, ludo_node_id node,
                                 const ludo_type_id *args, size_t count) {
    text_out name = {.arena = l->arena};
    ludo_put(&name, before);
    if (node != 0) {
        size_t length = 0;
        const char *text = ludo_program_text(l->program, node, &length);
        ludo_put_bytes(&name, text, length);
    }
    for (size_t i = 0; i < count; i++) {
        char type[96];
        const size_t length = ludo_type_name(l->program, args[i], type, sizeof type);
        ludo_put(&name, i == 0 ? "[" : ", ");
        ludo_put_bytes(&name, type, length < sizeof type ? length : sizeof type - 1);
        ludo_put(&name, i + 1 == count ? "]" : "");
    }
    l->no_memory = l->no_memory || name.failed;
    return name.failed ? "" : name.text;
}

/* What was being lowered, to go back to: a constant is lowered where it is first named. */
typedef struct suspended {
    lowered_function *fn;
    ludo_node_id node;
} suspended;

static suspended begin(lowering *l, lowered_function *fn, ludo_node_id node) {
    const suspended before = {l->fn, l->node};
    l->fn = fn;
    l->node = node;
    return before;
}

static void end(lowering *l, suspended before) {
    (void)ludo_lower_emit(l, (ir_instruction){.op = IR_RETURN}); /* when nothing did */
    emit_faults(l);
    l->fn = before.fn;
    l->node = before.node;
}

size_t ludo_lower_want(lowering *l, ludo_node_id decl, const ludo_type_id *type_args,
                       size_t count) {
    for (size_t i = 0; i < l->wanted_count; i++) {
        const wanted_function *it = &l->wanted[i];
        if (it->decl == decl && it->type_arg_count == count &&
            (count == 0 || memcmp(it->type_args, type_args, count * sizeof *type_args) == 0)) {
            return it->index;
        }
    }
    size_t index = 0;
    ir_function *fn = add_function(l, &index);
    wanted_function *wanted =
        grown(l, l->wanted, l->wanted_count, &l->wanted_capacity, sizeof *wanted);
    if (fn == NULL || wanted == NULL) {
        return 0;
    }
    fn->decl = decl;
    fn->name = function_name(l, "fn ", decl, type_args, count);
    l->wanted = wanted;
    wanted[l->wanted_count++] = (wanted_function){
        .decl = decl, .type_args = type_args, .type_arg_count = count, .index = index};
    return index;
}

static ir_temp parameter(lowering *l, ir_type type, size_t index) {
    return ludo_lower_emit(l, (ir_instruction){.op = IR_PARAMETER, .type = type, .bits = index});
}

/* A parameter that is one scalar gets a place of its own. An aggregate is the caller's copy, and a
   `!` one is the caller's place: both are behind the address that is passed. */
static void bind_parameters(lowering *l, ludo_node_id params, size_t index) {
    for (ludo_node_id it = ludo_lower_first(l, params); it != 0;
         it = ludo_lower_next(l, it), index++) {
        const ludo_type_id type = ludo_lower_type_of(l, it);
        const layout of = ludo_lower_layout(l, type, it);
        const bool by_place = ludo_lower_kind(l, ludo_lower_first(l, it)) == LUDO_AST_MUTABLE_TYPE;
        l->node = it;
        if (of.scalar != IR_NONE && !by_place) {
            const ir_temp value = parameter(l, of.scalar, index);
            const ir_address at = ludo_lower_bind(l, it, type);
            ludo_lower_store(l, of.scalar, at, value);
            continue;
        }
        l->places[it] = (ir_address){.base = IR_AT_TEMP, .which = parameter(l, IR_ADDRESS, index)};
    }
}

static void lower_function(lowering *l, const wanted_function *it) {
    if (l->facts[it->decl].state != LUDO_CHECK_CHECKED) {
        ludo_lower_refuse_pending(l, it->decl);
        return;
    }
    lowered_function fn = {.ir = l->out->functions[it->index],
                           .generics = ludo_lower_child(l, it->decl, LUDO_AST_GENERIC_PARAMS),
                           .type_args = it->type_args};
    const suspended before = begin(l, &fn, it->decl);
    fn.result = ludo_lower_concrete(l, ludo_lower_shape(l, l->facts[it->decl].type)->inner);
    size_t first = 0;
    const layout result = ludo_lower_layout(l, fn.result, it->decl);
    if (result.scalar == IR_NONE && result.size != 0) {
        fn.result_at = parameter(l, IR_ADDRESS, first++);
    }
    bind_parameters(l, ludo_lower_child(l, it->decl, LUDO_AST_PARAMS), first);
    ludo_lower_block(l, ludo_lower_child(l, it->decl, LUDO_AST_BLOCK));
    end(l, before);
}

/* ---- What outlives a call --------------------------------------------------------------- */

/* An offset has 31 bits in an instruction, and what aligns a value may add as much as its size. */
enum { AREA_MAX = 1 << 30 };

static ir_address place_global(lowering *l, ir_base base, ludo_node_id node, ludo_type_id type) {
    ir_program *out = l->out;
    ir_area *area = &out->build;
    const layout of = ludo_lower_layout(l, type, node);
    ir_global *globals =
        grown(l, out->globals, out->global_count, &out->global_capacity, sizeof *globals);
    if (globals == NULL) {
        return (ir_address){0};
    }
    out->globals = globals;
    ir_address at = {.base = base};
    if (base == IR_AT_PERSIST) {
        at.which = (uint32_t)out->persist_count++;
    } else {
        if (of.size > AREA_MAX - area->size) {
            (void)ludo_lower_refuse(l, node, "more than 1 GiB of constants and top-level bindings");
            return (ir_address){0};
        }
        area->align = of.align > area->align ? of.align : area->align;
        area->size = (area->size + of.align - 1) / of.align * of.align;
        at.offset = area->size;
        area->size += of.size;
    }
    globals[out->global_count++] =
        (ir_global){.node = node, .type = type, .at = at, .size = of.size, .align = of.align};
    globals[out->global_count - 1].owned = ludo_lower_owned(l, type, node);
    if (base == IR_AT_PERSIST) {
        globals[out->global_count - 1].shape = ludo_lower_persist_shape(l, type, node);
    }
    l->places[node] = at;
    return at;
}

ir_address ludo_lower_bind(lowering *l, ludo_node_id node, ludo_type_id type) {
    if (l->fn->is_top_level) {
        return place_global(l, IR_AT_GLOBAL, node, type);
    }
    return l->places[node] = ludo_lower_slot(l, ludo_lower_layout(l, type, node));
}

/* A constant's initialiser. A declared type comes before it. */
static ludo_node_id initialiser(const lowering *l, ludo_node_id decl) {
    const ludo_node_id first = ludo_lower_first(l, decl);
    const ludo_node_id second = ludo_lower_next(l, first);
    return second != 0 ? second : first;
}

/* Each has a function of its own, which is in the list once those it names are. */
ir_address ludo_lower_constant(lowering *l, ludo_node_id decl) {
    if (l->places[decl].base != IR_AT_NOTHING) {
        return l->places[decl];
    }
    if (l->facts[decl].state != LUDO_CHECK_CHECKED) {
        ludo_lower_refuse_pending(l, decl);
        return (ir_address){0};
    }
    size_t index = 0;
    lowered_function fn = {.ir = add_function(l, &index)};
    if (fn.ir == NULL) {
        return (ir_address){0};
    }
    fn.ir->name = function_name(l, "const ", decl, NULL, 0);
    const suspended before = begin(l, &fn, decl);
    const ludo_type_id type = ludo_lower_type_of(l, decl);
    const ir_address at = place_global(l, IR_AT_GLOBAL, decl, type);
    ludo_lower_into(l, initialiser(l, decl), type, at);
    end(l, before);
    size_t *order = grown(l, l->constants, l->constant_count, &l->constant_capacity, sizeof *order);
    if (order != NULL) {
        l->constants = order;
        order[l->constant_count++] = index;
    }
    return at;
}

/* ---- The program ------------------------------------------------------------------------ */

static ludo_node_id entry_root(const lowering *l) {
    const ludo_module *entry = &l->program->modules[l->program->module_count - 1];
    return entry->base + entry->file->ast.root;
}

static bool is_declaration(ludo_ast_kind kind) {
    return kind == LUDO_AST_ERROR || kind == LUDO_AST_EXPLICIT || kind == LUDO_AST_LIBRARY ||
           kind == LUDO_AST_USE || kind == LUDO_AST_ATTRIBUTE || kind == LUDO_AST_TYPE_DECL ||
           kind == LUDO_AST_CONST || kind == LUDO_AST_FN || kind == LUDO_AST_EXTERN_FN ||
           kind == LUDO_AST_EXTERN_ITEM || kind == LUDO_AST_FRAME || kind == LUDO_AST_IMPL;
}

/* ch5 2.4, 8.3: every module's assets and slots, whether or not anything names them, before the
   first statement. One that the runner did not find is a fault here (ch5 8.4). */
static void lower_extern(lowering *l, ludo_node_id it) {
    const ludo_type_id type = ludo_lower_type_of(l, it);
    const ludo_extern_class class_id = ludo_lower_shape(l, type)->extern_class;
    l->node = it;
    if (l->facts[it].state != LUDO_CHECK_CHECKED) {
        ludo_lower_refuse_pending(l, it);
        return;
    }
    if (class_id != LUDO_EXTERN_IMAGE && class_id != LUDO_EXTERN_STORAGE) {
        (void)ludo_lower_refuse(
            l, it, class_id == LUDO_EXTERN_FONT ? "a declared font" : "a declared shader");
        return;
    }
    const ir_fault missing = {.kind = LUDO_FAULT_MISSING_ASSET, .node = it};
    const ir_address at = place_global(l, IR_AT_GLOBAL, it, type);
    const ir_temp item = ludo_lower_const(l, IR_U32, it);
    const ir_temp none = ludo_lower_const(l, IR_U32, LUDO_HANDLE_NONE);
    const ir_temp id = ludo_lower_support(l, SUPPORT_DECLARED, IR_U32, &item, 1);
    const ir_temp is_there = ludo_lower_emit(
        l, (ir_instruction){
               .op = IR_COMPARE, .type = IR_U32, .comparison = IR_NOT_EQUAL, .a = id, .b = none});
    ludo_lower_jump(l, IR_JUMP_UNLESS, is_there, ludo_lower_fault(l, &missing, NULL));
    ludo_lower_store(l, IR_U32, at, id);
}

static void lower_externs(lowering *l) {
    for (size_t m = 0; m < l->program->module_count; m++) {
        const ludo_module *module = &l->program->modules[m];
        for (ludo_node_id it = ludo_lower_first(l, module->base + module->file->ast.root); it != 0;
             it = ludo_lower_next(l, it)) {
            if (ludo_lower_kind(l, it) == LUDO_AST_EXTERN_ITEM) {
                lower_extern(l, it);
            }
        }
    }
}

/* The initialiser runs unless a reload kept the value (ch5 4.4.1), which only the run knows, and
   so is what it keeps of one whose type changed (ch5 5.7). */
static void lower_persist(lowering *l, ludo_node_id it) {
    const ludo_type_id type = ludo_lower_type_of(l, it);
    l->node = it;
    const ir_address at = place_global(l, IR_AT_PERSIST, it, type);
    const ir_temp which = ludo_lower_const(l, IR_U32, at.which);
    const ir_temp kept = ludo_lower_support(l, SUPPORT_PERSIST_KEPT, IR_BOOL, &which, 1);
    const ir_label done = ludo_lower_label(l);
    ludo_lower_jump(l, IR_JUMP_IF, kept, done);
    l->persist = it;
    ludo_lower_into(l, ludo_lower_next(l, ludo_lower_first(l, it)), type, at);
    l->persist = 0;
    ludo_lower_persist_defaults(l, ludo_lower_persist_shape(l, type, it), which);
    (void)ludo_lower_support(l, SUPPORT_PERSIST_MADE, IR_NONE, &which, 1);
    ludo_lower_place_label(l, done);
}

/* The entry file's statements and `persist` initialisers, in source order (ch5 2.2, 2.4). */
static void lower_top_level(lowering *l) {
    lowered_function fn = {.ir = add_function(l, &l->out->top_level),
                           .result = LUDO_TYPE_ID_OF(LUDO_TYPE_UNIT),
                           .is_top_level = true};
    if (fn.ir == NULL) {
        return;
    }
    fn.ir->name = "top level";
    const suspended before = begin(l, &fn, entry_root(l));
    lower_externs(l);
    for (ludo_node_id it = ludo_lower_first(l, entry_root(l)); it != 0;
         it = ludo_lower_next(l, it)) {
        const ludo_ast_kind kind = ludo_lower_kind(l, it);
        if (is_declaration(kind)) {
            continue;
        }
        if (l->facts[it].state != LUDO_CHECK_CHECKED) {
            ludo_lower_refuse_pending(l, it);
        } else if (kind == LUDO_AST_PERSIST) {
            lower_persist(l, it);
        } else {
            ludo_lower_statement(l, it);
        }
    }
    end(l, before);
}

static void lower_frame(lowering *l) {
    const ludo_node_id decl = ludo_lower_child(l, entry_root(l), LUDO_AST_FRAME);
    if (decl == 0) {
        return;
    }
    if (l->facts[decl].state != LUDO_CHECK_CHECKED) {
        ludo_lower_refuse_pending(l, decl);
        return;
    }
    lowered_function fn = {.ir = add_function(l, &l->out->frame),
                           .result = LUDO_TYPE_ID_OF(LUDO_TYPE_UNIT)};
    if (fn.ir == NULL) {
        return;
    }
    l->out->has_frame = true;
    fn.ir->name = "frame";
    const suspended before = begin(l, &fn, decl);
    const ludo_node_id screen = ludo_lower_first(l, ludo_lower_child(l, decl, LUDO_AST_PARAMS));
    const ir_address at = ludo_lower_bind(l, screen, ludo_lower_type_of(l, screen));
    const ir_temp target = ludo_lower_support(l, SUPPORT_SCREEN, IR_U32, NULL, 0);
    ludo_lower_store(l, IR_U32, at, target);
    const ludo_node_id scratch = ludo_lower_next(l, screen);
    if (scratch != 0) { /* there is one, so its value says nothing */
        const ir_address arena = ludo_lower_bind(l, scratch, ludo_lower_type_of(l, scratch));
        const ir_temp zero = ludo_lower_const(l, IR_U32, 0);
        ludo_lower_store(l, IR_U32, arena, zero);
    }
    ludo_lower_block(l, ludo_lower_child(l, decl, LUDO_AST_BLOCK));
    end(l, before);
}

/* Last, because every constant is known then. */
static void lower_constants(lowering *l) {
    lowered_function fn = {.ir = add_function(l, &l->out->constants)};
    if (fn.ir == NULL) {
        return;
    }
    fn.ir->name = "constants";
    const suspended before = begin(l, &fn, 0);
    for (size_t i = 0; i < l->constant_count; i++) {
        (void)call_with(l, IR_CALL, l->constants[i], IR_NONE, NULL, 0);
    }
    end(l, before);
}

ludo_interp_status ludo_lower(const ludo_checked_program *program, ludo_arena *arena,
                              ir_program *out, ludo_diagnostic *refusal) {
    lowering l = {.nodes = program->ast.nodes, .facts = program->facts, .arena = arena, .out = out};
    *out = (ir_program){.checked = program, .build = {0, 1}};
    l.program = &l.instances.program;
    l.places = ludo_arena_alloc(arena, program->ast.count * sizeof *l.places);
    l.layouts = ludo_arena_alloc(arena, program->type_count * sizeof *l.layouts);
    if (!ludo_instance_types_open(&l.instances, program, arena) || l.places == NULL ||
        l.layouts == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    memset(l.layouts, 0, program->type_count * sizeof *l.layouts);
    memset(l.places, 0, program->ast.count * sizeof *l.places);
    lower_top_level(&l);
    lower_frame(&l);
    for (size_t i = 0; i < l.wanted_count && !l.no_memory && l.refused == NULL; i++) {
        const wanted_function it = l.wanted[i]; /* the list may move as it grows */
        lower_function(&l, &it);
    }
    lower_constants(&l);
    if (l.no_memory) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    if (l.refused != NULL) {
        return ludo_refusal(program, arena, l.refused_at, l.refused, ludo_refusal_advice(program),
                            refusal)
                   ? LUDO_INTERP_UNCHECKED
                   : LUDO_INTERP_OUT_OF_MEMORY;
    }
    return LUDO_INTERP_OK;
}
