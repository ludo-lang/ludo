/* The interpreter as an engine. */
#include "engine.h"

static ludo_interp_status start(const ludo_checked_program *program, const ludo_host *host,
                                const ludo_host_constants *constants, void **out) {
    ludo_interp *in = NULL;
    const ludo_interp_status status = ludo_interp_create(program, host, constants, &in);
    *out = in;
    return status;
}

static ludo_interp_status frame(void *run, const ludo_frame_input *input) {
    return ludo_interp_frame(run, input);
}

static bool fault(void *run, ludo_diagnostic *out) { return ludo_interp_fault_report(run, out); }

static void stop(void *run) { ludo_interp_destroy(run); }

const engine interpreter = {
    .name = "interpreter", .start = start, .frame = frame, .fault = fault, .stop = stop};
