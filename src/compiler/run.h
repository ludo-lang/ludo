/* A run of compiled code, as the generated code and the support code see it.
   Private to src/compiler/. */
#ifndef LUDO_RUN_H
#define LUDO_RUN_H

#include "code_memory.h"
#include "heap.h"
#include "interp/fault.h"
#include "interp/stack.h"
#include "interp/target.h"
#include "interp/text.h"
#include "ludo_compiler.h"
#include "persist.h"
#include "rooms.h"
#include "support.h"
#include "x64.h"

/* What the machine code reaches through its one reserved register (x64.h). So the code holds no
   address of its own, and runs wherever it is put. */
typedef struct machine_context {
    void *entry_stack;        /* where to go back to when the run ends in the middle */
    const void *stack_low;    /* where the system lets the stack grow to, or NULL */
    void *stack_end;          /* a function whose frame would reach below it does not start */
    uint8_t *const *persists; /* the memory behind each ir_base that is not of a frame: this */
    uint8_t *globals;         /* is the address of each `persist` */
    const uint8_t *literals;
    const support_row *support;
    void (*stopped)(ludo_compiled *run, const void *frame);
    void (*unstarted)(ludo_compiled *run, const void *frame);
} machine_context;

/* The text of a build's literals. Every one that a build has played with is kept until the run
   is closed, because a `string` in a `persist` may point into any of them (ch5 4.5.9). A build
   whose text is the same, byte for byte, as one that is kept uses that. */
typedef struct literals {
    ludo_arena arena; /* this struct and the text */
    struct literals *earlier;
    const uint8_t *bytes;
    size_t size;
} literals;

/* A `persist` whose type a reload changed. Neither for any other. */
typedef struct changed_persist {
    const ir_global *was; /* in the build before */
    const ir_global *now;
} changed_persist;

/* A struct of this type with its defaults in it. The fields that have none are not to be read. */
typedef struct persist_defaults {
    ludo_type_id type;
    const uint8_t *bytes;
    struct persist_defaults *next;
} persist_defaults;

/* What a reload could not keep, for the developer to know. */
typedef struct persist_notice {
    ludo_diagnostic told;
    struct persist_notice *next;
} persist_notice;

/* One program, compiled. Its code and its globals go with it. Its literals and its `persist`
   values are the run's: of these it has only the addresses. */
typedef struct build {
    ludo_arena arena; /* this struct, the list, the globals and the report */
    ir_program list;
    x64_program code;
    code_memory memory;
    uint8_t *globals;
    const ludo_host_constants *constants;
    literals *literals;
    bool literals_are_new; /* not among the run's yet */
    persist **persists;
    uint8_t **places;           /* where the value of each is, for the code */
    bool *kept;                 /* whether it is the value of the build before */
    changed_persist *changed;   /* by the same index */
    persist_defaults *defaults; /* good while a reload runs top level */
    persist_notice *notices;
    const struct build *before; /* while a reload runs this one's top level, or NULL */
    fault_state fault;
    ludo_diagnostic report; /* the refusal's or the fault's, once `reported` */
    bool reported;
} build;

struct ludo_compiled {
    machine_context machine; /* first: the reserved register points here */
    ludo_arena arena;        /* this struct */
    const void *stack_low;   /* for the machine context of each build */
    build *build;            /* the one that plays */
    build *failed;           /* the last reload's, if that failed: its report, and no code */
    literals *literals;      /* the last one first */
    rooms rooms;             /* what the running calls have that the stack has no space for */
    heap heap;               /* what Lists hold */
    ludo_arena text_memory;
    ludo_text_builder text; /* the `format` that is under way */
    const ludo_host *host;
    const ludo_host_constants *constants; /* the build's */
    ludo_targets targets;                 /* what each shows now (ch6 4.2.9) */
    const ludo_frame_input *input;        /* this turn's latch (ch6 6.8.1); NULL outside a frame */
    ludo_node_id host_call;               /* the drawing call that the host has now, or 0 */
    ludo_interp_status status;            /* why the code came back early */
    uint64_t frames; /* the frame entry's calls so far, the running one included */
};

/* Ends the run with a fault, for a support function that then gives false. Its calls are read off
   the stack. */
void ludo_run_fault(ludo_compiled *run, const fault_state *of);
/* The same for what compiled code does not do, which only the run could find out. */
void ludo_run_refuse(ludo_compiled *run, ludo_node_id node, const char *what);

#endif
