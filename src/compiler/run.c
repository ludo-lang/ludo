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

static ludo_interp_status compile(const ludo_checked_program *program, build *out,
                                  ludo_diagnostic *refusal) {
    const ludo_interp_status status = ludo_lower(program, &out->arena, &out->list, refusal);
    if (status != LUDO_INTERP_OK) {
        return status;
    }
    out->globals = area(&out->arena, out->list.build);
    return out->globals != NULL && ludo_x64_generate(&out->list, &out->arena, &out->code) &&
                   ludo_code_memory_make(out->code.bytes, out->code.size, &out->memory)
               ? LUDO_INTERP_OK
               : LUDO_INTERP_OUT_OF_MEMORY;
}

static void stopped(ludo_compiled *run, const void *frame);

ludo_interp_status ludo_compiled_open(const ludo_checked_program *program, ludo_compiled **out) {
    ludo_arena arena = {0};
    ludo_compiled *run = ludo_arena_alloc(&arena, sizeof *run);
    *out = run;
    if (run == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    *run = (ludo_compiled){.arena = arena};
    const ludo_interp_status status = compile(program, &run->build, &run->refusal);
    run->refused = status == LUDO_INTERP_UNCHECKED;
    if (status != LUDO_INTERP_OK) {
        return status;
    }
    run->machine = (machine_context){.persists = area(&run->arena, run->build.list.persists),
                                     .globals = run->build.globals,
                                     .literals = run->build.list.literals,
                                     .support = ludo_support,
                                     .stopped = stopped};
    return run->machine.persists != NULL ? LUDO_INTERP_OK : LUDO_INTERP_OUT_OF_MEMORY;
}

void ludo_compiled_close(ludo_compiled *run) {
    if (run == NULL) {
        return;
    }
    ludo_code_memory_free(&run->build.memory);
    ludo_arena_destroy(&run->build.arena);
    /* The run itself is in this one. */
    ludo_arena arena = run->arena;
    ludo_arena_destroy(&arena);
}

/* ---- Running it ------------------------------------------------------------------------- */

static ludo_interp_status enter(ludo_compiled *run, size_t function) {
    const uint8_t *code = run->build.memory.bytes;
    const void *way_in = code + run->build.code.enter;
    x64_enter *call = NULL;
    memcpy(&call, &way_in, sizeof call); /* C has no conversion from an object to a function */
    run->status = LUDO_INTERP_OK;
    return call(run, code + run->build.code.functions[function]) != 0 ? LUDO_INTERP_OK
                                                                      : run->status;
}

ludo_interp_status ludo_compiled_start(ludo_compiled *run, const ludo_host *host,
                                       const ludo_host_constants *constants) {
    if (ludo_host_check(host) != LUDO_HOST_OK || ludo_constants_check(constants) != LUDO_HOST_OK) {
        return LUDO_INTERP_BAD_ARGUMENT;
    }
    run->host = host;
    run->constants = constants;
    const ludo_interp_status status = enter(run, run->build.list.constants);
    return status == LUDO_INTERP_OK ? enter(run, run->build.list.top_level) : status;
}

ludo_interp_status ludo_compiled_frame(ludo_compiled *run, const ludo_frame_input *input) {
    if (!run->build.list.has_frame) {
        return LUDO_INTERP_UNCHECKED;
    }
    run->frames++;
    run->input = input;
    const ludo_interp_status status = enter(run, run->build.list.frame);
    run->input = NULL;
    return status;
}

/* ---- Faults ----------------------------------------------------------------------------- */

/* A text that the program worked out, copied for the report. NULL when there is no memory. */
static const char *kept(ludo_compiled *run, const support_view *text) {
    char *made = ludo_arena_alloc(&run->arena, (size_t)text->count + 1);
    if (made != NULL) {
        if (text->count != 0) {
            memcpy(made, text->items, (size_t)text->count);
        }
        made[text->count] = '\0';
    }
    return made;
}

bool ludo_support_fault(ludo_compiled *run, uint64_t *cells) {
    const ir_fault *of = &run->build.list.faults[cells[0]];
    run->status = LUDO_INTERP_FAULT;
    run->fault = (fault_state){.kind = of->kind,
                               .node = of->node,
                               .operation = of->operation,
                               .message = of->message,
                               .value_count = of->value_count};
    for (size_t i = 0; i < of->value_count; i++) {
        run->fault.values[i] = (ludo_fault_value){of->names[i], cells[1 + i], of->is_signed[i]};
    }
    if (of->has_text) {
        run->fault.reason = kept(run, ludo_cell_address(cells[1 + of->value_count]));
    }
    return false;
}

static const x64_site *site_at(const ludo_compiled *run, const void *address) {
    const x64_program *code = &run->build.code;
    const size_t offset = (size_t)((uintptr_t)address - (uintptr_t)run->build.memory.bytes);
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

/* The chain of calls, read off the frames while they are still there. frame is the innermost
   function's rbp, or NULL when a function found no stack to start on. */
static void stopped(ludo_compiled *run, const void *frame) {
    fault_state *of = &run->fault;
    if (frame == NULL) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
    }
    while (frame != NULL) {
        const void *words[2]; /* the caller's rbp, and where the call returns to */
        memcpy(words, frame, sizeof words);
        const x64_site *site = site_at(run, words[1]);
        fault_call *calls = NULL;
        if (site != NULL) {
            calls = ludo_arena_grow(&run->arena, of->calls, of->call_count, &of->call_capacity,
                                    sizeof *calls);
        }
        if (calls != NULL) { /* with no memory the chain is cut, as the interpreter's is */
            of->calls = calls;
            calls[of->call_count++] = (fault_call){site->call, site->callee};
        }
        frame = words[0];
    }
}

bool ludo_compiled_report(ludo_compiled *run, ludo_diagnostic *out) {
    if (run->refused) {
        *out = run->refusal;
        return true;
    }
    return run->fault.kind != LUDO_FAULT_NONE &&
           ludo_fault_diagnose(run->build.list.checked, run->constants, &run->fault, run->frames,
                               &run->arena, out);
}
