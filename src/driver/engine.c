/* The interpreter as an engine. */
#include "engine.h"

typedef struct interpreted {
    ludo_arena arena;
    const ludo_checked_program *program;
    ludo_interp *interp; /* once it is started */
} interpreted;

static ludo_interp_status open_run(const ludo_checked_program *program, void **out) {
    ludo_arena arena = {0};
    interpreted *run = ludo_arena_alloc(&arena, sizeof *run);
    *out = run;
    if (run == NULL) {
        return LUDO_INTERP_OUT_OF_MEMORY;
    }
    *run = (interpreted){.arena = arena, .program = program};
    return LUDO_INTERP_OK;
}

static ludo_interp_status start(void *run, const ludo_host *host,
                                const ludo_host_constants *constants) {
    interpreted *it = run;
    return ludo_interp_create(it->program, host, constants, &it->interp);
}

static ludo_interp_status frame(void *run, const ludo_frame_input *input) {
    return ludo_interp_frame(((interpreted *)run)->interp, input);
}

static bool report(void *run, ludo_diagnostic *out) {
    ludo_interp *in = ((interpreted *)run)->interp;
    return in != NULL && ludo_interp_fault_report(in, out);
}

static ludo_node_id host_call(void *run) {
    ludo_interp *in = ((interpreted *)run)->interp;
    return in != NULL ? ludo_interp_host_call(in) : 0;
}

static void stop(void *run) {
    interpreted *it = run;
    if (it == NULL) {
        return;
    }
    ludo_interp_destroy(it->interp);
    ludo_arena arena = it->arena; /* it is in there itself */
    ludo_arena_destroy(&arena);
}

const bool *interpreter_executed(void *run) {
    ludo_interp *in = ((interpreted *)run)->interp;
    return in != NULL ? ludo_interp_executed(in) : NULL;
}

const engine interpreter = {.name = "interpreter",
                            .open = open_run,
                            .start = start,
                            .frame = frame,
                            .report = report,
                            .host_call = host_call,
                            .stop = stop};
