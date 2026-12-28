/* A run: one program compiled, its memory, and the way in to its code. */
#include "run.h"
#include "lower.h"

bool ludo_compiler_runs_here(void) { return ludo_code_memory_supported(); }

/* ---- Making it -------------------------------------------------------------------------- */

/* Memory for an area, zeroed, at the alignment it asks for. */
static uint8_t *area(ludo_arena *arena, ir_area of) {
    uint8_t *made = ludo_arena_alloc(arena, (size_t)of.size + of.align);
    if (made == NULL) {
        return NULL;
    }
    memset(made, 0, (size_t)of.size + of.align);
    return made + (of.align - (uintptr_t)made % of.align) % of.align;
}

static void free_build(build *it) {
    if (it == NULL) {
        return;
    }
    ludo_code_memory_free(&it->memory);
    ludo_arena arena = it->arena; /* it is in there itself */
    ludo_arena_destroy(&arena);
}

static ludo_interp_status generate(build *out) {
    out->globals = area(&out->arena, out->list.build);
    return out->globals != NULL && ludo_x64_generate(&out->list, &out->arena, &out->code) &&
                   ludo_code_memory_make(out->code.bytes, out->code.size, &out->memory)
               ? LUDO_INTERP_OK
               : LUDO_INTERP_OUT_OF_MEMORY;
}

/* *out is NULL when there was no memory for one. It has no literals and no `persist` yet. */
static ludo_interp_status compile(const ludo_checked_program *program, build **out) {
    ludo_arena arena = {0};
    build *made = ludo_arena_alloc(&arena, sizeof *made);
    *out = made;
    if (made == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    *made = (build){.arena = arena};
    const ludo_interp_status status = ludo_lower(program, &made->arena, &made->list, &made->report);
    made->reported = status == LUDO_INTERP_UNCHECKED;
    return status == LUDO_INTERP_OK ? generate(made) : status;
}

/* ---- What the run holds for a build ------------------------------------------------------- */

static bool find_literals(const ludo_compiled *run, build *it) {
    const ir_program *list = &it->list;
    for (literals *held = run->literals; held != NULL; held = held->earlier) {
        if (held->size == list->literal_size &&
            (held->size == 0 || memcmp(held->bytes, list->literals, held->size) == 0)) {
            it->literals = held;
            return true;
        }
    }
    ludo_arena arena = {0};
    literals *made = ludo_arena_alloc(&arena, sizeof *made);
    uint8_t *bytes = ludo_arena_alloc(&arena, list->literal_size + 1);
    if (made == NULL || bytes == NULL) {
        ludo_arena_destroy(&arena);
        return false;
    }
    if (list->literal_size != 0) {
        memcpy(bytes, list->literals, list->literal_size);
    }
    *made = (literals){.arena = arena, .bytes = bytes, .size = list->literal_size};
    it->literals = made;
    it->literals_are_new = true;
    return true;
}

static void free_literals(literals *it) {
    ludo_arena arena = it->arena;
    ludo_arena_destroy(&arena);
}

/* The memory of each `persist`: the old build's own for one that goes on, or fresh. Of one whose
   type changed, top level brings over what it keeps, once its initialiser ran. */
static bool find_persists(build *it, const build *old) {
    const size_t count = it->list.persist_count;
    persist **persists = ludo_arena_alloc(&it->arena, (count + 1) * sizeof *persists);
    uint8_t **places = ludo_arena_alloc(&it->arena, (count + 1) * sizeof *places);
    bool *kept = ludo_arena_alloc(&it->arena, (count + 1) * sizeof *kept);
    changed_persist *changed = ludo_arena_alloc(&it->arena, (count + 1) * sizeof *changed);
    if (persists == NULL || places == NULL || kept == NULL || changed == NULL) {
        return false;
    }
    memset(persists, 0, (count + 1) * sizeof *persists); /* for let_go, if one is not made */
    memset(kept, 0, (count + 1) * sizeof *kept);
    memset(changed, 0, (count + 1) * sizeof *changed);
    it->persists = persists;
    it->places = places;
    it->kept = kept;
    it->changed = changed;
    it->before = old;
    for (size_t i = 0; i < it->list.global_count; i++) {
        const ir_global *of = &it->list.globals[i];
        if (of->at.base != IR_AT_PERSIST) {
            continue;
        }
        const size_t which = of->at.which;
        const ir_global *was = old != NULL ? ludo_persist_before(&old->list, &it->list, of) : NULL;
        kept[which] = was != NULL && ludo_persist_goes_on(&old->list, was, &it->list, of);
        if (was != NULL && !kept[which]) {
            changed[which] = (changed_persist){was, of};
        }
        persists[which] = kept[which] ? old->persists[was->at.which] : ludo_persist_make(of);
        if (persists[which] == NULL) {
            return false;
        }
        places[which] = persists[which]->bytes;
    }
    return true;
}

/* Gives back a build that never came to play, and what the run would have held for it. Its
   report stays. */
static void let_go(build *it) {
    for (size_t i = 0; it->persists != NULL && i < it->list.persist_count; i++) {
        if (it->persists[i] != NULL && !it->kept[i]) {
            ludo_persist_free(it->persists[i]);
        }
    }
    it->persists = NULL;
    if (it->literals_are_new) {
        free_literals(it->literals);
        it->literals_are_new = false;
    }
    ludo_code_memory_free(&it->memory);
}

/* Gives back a build that another one has taken over from: its code, its globals, and the
   `persist` values that did not go on. Nothing that is left can point into them, because a
   `persist` stores no function (ch5 4.5.3) and no view (ch3 6.3). */
static void retire(build *old, const build *by) {
    for (size_t i = 0; i < old->list.persist_count; i++) {
        bool goes_on = false;
        for (size_t k = 0; by != NULL && k < by->list.persist_count && !goes_on; k++) {
            goes_on = by->persists[k] == old->persists[i];
        }
        if (!goes_on) {
            ludo_persist_free(old->persists[i]);
        }
    }
    free_build(old);
}

/* ---- Running it ------------------------------------------------------------------------- */

static void stopped(ludo_compiled *run, const void *frame);
static void unstarted(ludo_compiled *run, const void *frame);

static void use(ludo_compiled *run, build *it) {
    run->build = it;
    run->constants = it->constants;
    run->machine = (machine_context){.persists = it->places,
                                     .globals = it->globals,
                                     .literals = it->literals->bytes,
                                     .support = ludo_support,
                                     .stopped = stopped,
                                     .unstarted = unstarted,
                                     .stack_low = run->stack_low};
}

static ludo_interp_status enter(ludo_compiled *run, size_t function) {
    const uint8_t *code = run->build->memory.bytes;
    const void *way_in = code + run->build->code.enter;
    x64_enter *call = NULL;
    memcpy(&call, &way_in, sizeof call); /* C has no conversion from an object to a function */
    run->status = LUDO_INTERP_OK;
    run->rooms.used = 0; /* a run that was stopped gave none back */
    run->text.count = 0;
    return call(run, code + run->build->code.functions[function]) != 0 ? LUDO_INTERP_OK
                                                                       : run->status;
}

/* The constants, then top level. The build plays from then on if that went well. */
static ludo_interp_status begin(ludo_compiled *run) {
    const ludo_interp_status status = enter(run, run->build->list.constants);
    return status == LUDO_INTERP_OK ? enter(run, run->build->list.top_level) : status;
}

static void hold_literals(ludo_compiled *run) {
    build *it = run->build;
    if (it->literals_are_new) {
        it->literals->earlier = run->literals;
        run->literals = it->literals;
        it->literals_are_new = false;
    }
}

ludo_interp_status ludo_compiled_open(const ludo_checked_program *program, ludo_compiled **out) {
    ludo_arena arena = {0};
    ludo_compiled *run = ludo_arena_alloc(&arena, sizeof *run);
    *out = run;
    if (run == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    *run = (ludo_compiled){.arena = arena, .stack_low = ludo_stack_low()};
    run->text.arena = &run->text_memory;
    ludo_interp_status status = compile(program, &run->build);
    if (status == LUDO_INTERP_OK &&
        (!find_literals(run, run->build) || !find_persists(run->build, NULL))) {
        status = LUDO_INTERP_OUT_OF_MEMORY;
    }
    if (status == LUDO_INTERP_OK) {
        hold_literals(run);
        use(run, run->build);
    } else if (run->build != NULL) {
        let_go(run->build);
    }
    return status;
}

void ludo_compiled_close(ludo_compiled *run) {
    if (run == NULL) {
        return;
    }
    if (run->build != NULL && run->build->persists != NULL) {
        retire(run->build, NULL);
    } else {
        free_build(run->build);
    }
    free_build(run->failed);
    for (literals *it = run->literals; it != NULL;) {
        literals *earlier = it->earlier;
        free_literals(it);
        it = earlier;
    }
    ludo_rooms_free(&run->rooms);
    ludo_heap_free(&run->heap);
    ludo_arena_destroy(&run->text_memory);
    ludo_arena arena = run->arena; /* the run itself is in this one */
    ludo_arena_destroy(&arena);
}

ludo_interp_status ludo_compiled_start(ludo_compiled *run, const ludo_host *host,
                                       const ludo_host_constants *constants) {
    if (ludo_host_check(host) != LUDO_HOST_OK || ludo_constants_check(constants) != LUDO_HOST_OK) {
        return LUDO_INTERP_BAD_ARGUMENT;
    }
    run->host = host;
    run->build->constants = constants;
    run->constants = constants;
    const ludo_interp_status status = begin(run);
    ludo_heap_end_turn(&run->heap, run->build, false);
    return status;
}

ludo_interp_status ludo_compiled_frame(ludo_compiled *run, const ludo_frame_input *input) {
    if (!run->build->list.has_frame) {
        return LUDO_INTERP_UNCHECKED;
    }
    run->frames++;
    run->input = input;
    run->camera = ludo_camera_identity(run->constants->canvas_size); /* ch5 3.8 */
    const ludo_interp_status status = enter(run, run->build->list.frame);
    run->input = NULL;
    ludo_heap_end_turn(&run->heap, run->build, false);
    return status;
}

size_t ludo_compiled_memory(const ludo_compiled *run) {
    size_t held = ludo_arena_size(&run->arena) + ludo_arena_size(&run->text_memory) +
                  ludo_heap_size(&run->heap) + (size_t)run->rooms.total;
    if (run->build != NULL) {
        held += ludo_arena_size(&run->build->arena) + run->build->memory.size;
        for (size_t i = 0; run->build->persists != NULL && i < run->build->list.persist_count;
             i++) {
            held += ludo_arena_size(&run->build->persists[i]->arena);
        }
    }
    for (const literals *it = run->literals; it != NULL; it = it->earlier) {
        held += ludo_arena_size(&it->arena);
    }
    return held;
}

/* ---- Reloading it ------------------------------------------------------------------------ */

/* A top level may write a `persist`, and one that then faults must leave it as it was (ch5
   6.2.6). So the values that go on are copied first, and with them the items of every List they
   lead to. A List that top level has grown has its old items still, because nothing is given back
   before it has ended. */
typedef struct saved {
    void *place;
    void *copy;
    size_t size;
    struct saved *next;
} saved;

typedef struct saving {
    ludo_arena *arena;
    saved *items;
} saving;

static bool save(saving *to, void *place, size_t size) {
    saved *made = ludo_arena_alloc(to->arena, sizeof *made);
    void *copy = ludo_arena_alloc(to->arena, size);
    if (made == NULL || copy == NULL) {
        return false;
    }
    if (size != 0) {
        memcpy(copy, place, size);
    }
    *made = (saved){.place = place, .copy = copy, .size = size, .next = to->items};
    to->items = made;
    return true;
}

static bool save_items(void *context, const support_list *list, uint32_t item_size) {
    return save(context, list->items, (size_t)(list->count * item_size));
}

static bool save_kept(const build *it, const build *old, saving *to) {
    for (size_t i = 0; i < it->list.persist_count; i++) {
        if (it->kept[i] && !save(to, it->persists[i]->bytes, it->persists[i]->size)) {
            return false;
        }
    }
    return ludo_visit_lists(old, save_items, to);
}

static void put_back(const saving *from) {
    for (const saved *it = from->items; it != NULL; it = it->next) {
        if (it->size != 0) {
            memcpy(it->place, it->copy, it->size);
        }
    }
}

static ludo_interp_status swap(ludo_compiled *run, build *made) {
    build *old = run->build;
    ludo_arena copies = {0};
    saving saved = {.arena = &copies};
    if (!find_literals(run, made) || !find_persists(made, old) || !save_kept(made, old, &saved)) {
        ludo_arena_destroy(&copies);
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    use(run, made);
    const ludo_interp_status status = begin(run);
    made->before = NULL;
    if (status == LUDO_INTERP_OK) {
        hold_literals(run);
        retire(old, made);
    } else {
        put_back(&saved);
        use(run, old);
    }
    ludo_arena_destroy(&copies);
    ludo_heap_end_turn(&run->heap, run->build, true);
    return status;
}

static bool report_of(build *it, uint64_t frame, ludo_diagnostic *out);

ludo_interp_status ludo_compiled_reload(ludo_compiled *run, const ludo_checked_program *program,
                                        const ludo_host_constants *constants,
                                        ludo_diagnostic *why) {
    *why = (ludo_diagnostic){0};
    free_build(run->failed);
    run->failed = NULL;
    if (run->host == NULL || ludo_constants_check(constants) != LUDO_HOST_OK) {
        return LUDO_INTERP_BAD_ARGUMENT;
    }
    build *made = NULL;
    ludo_interp_status status = compile(program, &made);
    if (made == NULL) {
        return status;
    }
    made->constants = constants;
    status = status == LUDO_INTERP_OK ? swap(run, made) : status;
    if (status != LUDO_INTERP_OK) {
        if (!report_of(made, 0, why)) { /* no frame of it has run */
            *why = (ludo_diagnostic){0};
        }
        let_go(made);
        run->failed = made;
    }
    return status;
}

/* ---- Faults ----------------------------------------------------------------------------- */

void ludo_run_fault(ludo_compiled *run, const fault_state *of) {
    run->status = LUDO_INTERP_FAULT;
    run->build->reported = false; /* a report of an earlier fault is not this one's */
    run->build->fault = *of;
}

void ludo_run_refuse(ludo_compiled *run, ludo_node_id node, const char *what) {
    build *of = run->build;
    run->status = LUDO_INTERP_UNCHECKED;
    /* The interpreter stops here too, so there is nothing to advise. */
    of->reported = ludo_refusal(of->list.checked, &of->arena, node, what, "", &of->report);
}

bool ludo_support_fault(ludo_compiled *run, uint64_t *cells) {
    const ir_fault *of = &run->build->list.faults[cells[0]];
    fault_state found = {.kind = of->kind,
                         .node = of->node,
                         .operation = of->operation,
                         .message = of->message,
                         .value_count = of->value_count};
    for (size_t i = 0; i < of->value_count; i++) {
        found.values[i] = (ludo_fault_value){of->names[i], cells[1 + i], of->is_signed[i]};
    }
    if (of->has_text) {
        const support_view *text = ludo_cell_address(cells[1 + of->value_count]);
        found.reason =
            ludo_arena_text(&run->build->arena, (const char *)text->items, (size_t)text->count);
    }
    ludo_run_fault(run, &found);
    return false;
}

static const x64_site *site_at(const ludo_compiled *run, const void *address) {
    const x64_program *code = &run->build->code;
    const size_t offset = (size_t)((uintptr_t)address - (uintptr_t)run->build->memory.bytes);
    size_t low = 0;
    size_t high = code->site_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (code->sites[middle].offset < offset) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low < code->site_count && code->sites[low].offset == offset ? &code->sites[low] : NULL;
}

/* The function whose code begins at the address. */
static ludo_node_id function_at(const build *of, const void *address) {
    const size_t offset = (size_t)((uintptr_t)address - (uintptr_t)of->memory.bytes);
    size_t i = 0;
    while (i < of->list.function_count && of->code.functions[i] != offset) {
        i++;
    }
    return i < of->list.function_count ? of->list.functions[i]->decl : 0;
}

/* What a call called. frame is the callee's: past its two words is the caller's rsp. */
static ludo_node_id callee_of(const build *of, const x64_site *site, const void *frame) {
    if (site->callee != 0 || site->callee_cell == 0) {
        return site->callee;
    }
    const void *address = NULL;
    memcpy(&address, (const uint8_t *)frame + 2 * sizeof address + site->callee_cell,
           sizeof address);
    return function_at(of, address);
}

/* The chain of calls, read off the frames while they are still there. frame is the innermost
   function's rbp. */
static void stopped(ludo_compiled *run, const void *frame) {
    fault_state *of = &run->build->fault;
    while (frame != NULL) {
        const void *words[2]; /* the caller's rbp, and where the call returns to */
        memcpy(words, frame, sizeof words);
        const x64_site *site = site_at(run, words[1]);
        fault_call *calls = NULL;
        if (site != NULL) {
            calls = ludo_arena_grow(&run->build->arena, of->calls, of->call_count,
                                    &of->call_capacity, sizeof *calls);
        }
        if (calls != NULL) { /* with no memory the chain is cut, as the interpreter's is */
            of->calls = calls;
            calls[of->call_count++] = (fault_call){site->call, callee_of(run->build, site, frame)};
        }
        frame = words[0];
    }
}

/* A function has no memory for its frame, of which it has made only the first two words. The fault
   is the call's, in its caller (ch5 6.1.9). What the run itself starts with is called by no call.
 */
static void unstarted(ludo_compiled *run, const void *frame) {
    const void *words[2];
    memcpy(words, frame, sizeof words);
    const x64_site *site = site_at(run, words[1]);
    if (site == NULL) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
        return;
    }
    ludo_run_fault(run, &(fault_state){.kind = LUDO_FAULT_CALL_DEPTH,
                                       .node = site->call,
                                       .callee = callee_of(run->build, site, frame)});
    stopped(run, words[0]);
}

static bool report_of(build *it, uint64_t frame, ludo_diagnostic *out) {
    if (!it->reported && it->fault.kind != LUDO_FAULT_NONE) {
        it->reported = ludo_fault_diagnose(it->list.checked, it->constants, &it->fault, frame,
                                           &it->arena, &it->report);
    }
    *out = it->report;
    return it->reported;
}

bool ludo_compiled_notice(const ludo_compiled *run, size_t index, ludo_diagnostic *out) {
    const persist_notice *it = run->build->notices;
    for (; it != NULL && index != 0; index--) {
        it = it->next;
    }
    if (it != NULL) {
        *out = it->told;
    }
    return it != NULL;
}

ludo_node_id ludo_compiled_host_call(const ludo_compiled *run) { return run->host_call; }

bool ludo_compiled_report(ludo_compiled *run, ludo_diagnostic *out) {
    return run->build != NULL && report_of(run->build, run->frames, out);
}
