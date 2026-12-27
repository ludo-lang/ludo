/* A run of compiled code, as the generated code and the support code see it.
   Private to src/compiler/. */
#ifndef LUDO_RUN_H
#define LUDO_RUN_H

#include "code_memory.h"
#include "interp/fault.h"
#include "ludo_compiler.h"
#include "support.h"
#include "x64.h"

/* What the machine code reaches through its one reserved register (x64.h). So the code holds no
   address of its own, and runs wherever it is put. */
typedef struct machine_context {
    void *entry_stack; /* where to go back to when the run ends in the middle */
    void *stack_end;   /* a function whose frame would reach below it does not start */
    uint8_t *persists; /* the memory behind each ir_base that is not of a frame */
    uint8_t *globals;
    uint8_t *literals;
    const support_row *support;
    void (*stopped)(ludo_compiled *run, const void *frame);
} machine_context;

/* One program, compiled. Its code, its globals and its literals are its own; `persist` is the
   run's. */
typedef struct build {
    ludo_arena arena;
    ir_program list;
    x64_program code;
    code_memory memory;
    uint8_t *globals;
} build;

struct ludo_compiled {
    machine_context machine; /* first: the reserved register points here */
    ludo_arena arena;        /* this struct, `persist`, and the reports */
    build build;
    const ludo_host *host;
    const ludo_host_constants *constants;
    const ludo_frame_input *input; /* this turn's latch (ch6 6.8.1); NULL outside a frame */
    ludo_interp_status status;     /* why the code came back early */
    fault_state fault;
    uint64_t frames; /* the frame entry's calls so far, the running one included */
    ludo_diagnostic refusal;
    bool refused;
};

#endif
