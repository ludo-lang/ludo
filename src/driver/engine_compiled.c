/* Compiled code as an engine (ADR-0071). */
#include "engine.h"
#include "ludo_compiler.h"

static ludo_interp_status open_run(const ludo_checked_program *program, void **out) {
    ludo_compiled *run = NULL;
    const ludo_interp_status status = ludo_compiled_open(program, &run);
    *out = run;
    return status;
}

static ludo_interp_status start(void *run, const ludo_host *host,
                                const ludo_host_constants *constants) {
    return ludo_compiled_start(run, host, constants);
}

static ludo_interp_status frame(void *run, const ludo_frame_input *input) {
    return ludo_compiled_frame(run, input);
}

static ludo_interp_status reload(void *run, const ludo_checked_program *program,
                                 const ludo_host_constants *constants, ludo_diagnostic *why) {
    return ludo_compiled_reload(run, program, constants, why);
}

static bool notice(void *run, size_t index, ludo_diagnostic *out) {
    return ludo_compiled_notice(run, index, out);
}

static bool report(void *run, ludo_diagnostic *out) { return ludo_compiled_report(run, out); }

static ludo_node_id host_call(void *run) { return ludo_compiled_host_call(run); }

static void stop(void *run) { ludo_compiled_close(run); }

const engine compiled = {.name = "compiled code",
                         .open = open_run,
                         .start = start,
                         .frame = frame,
                         .reload = reload,
                         .notice = notice,
                         .report = report,
                         .host_call = host_call,
                         .stop = stop};
