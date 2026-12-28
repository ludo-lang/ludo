/* What runs a program for the runner: the interpreter, or the code that the keeper compiler
   makes (ADR-0071). The runner, and the test that compares two runs, know no more of either
   than this. */
#ifndef LUDO_DRIVER_ENGINE_H
#define LUDO_DRIVER_ENGINE_H

#include "ludo_interp.h"

typedef struct engine {
    const char *name;

    /* Gets a checked program ready, before there is a window or a host. *out is the run, which
       every member below takes. It is set unless there was no memory for one, and stop takes it
       however this went. UNCHECKED when the engine cannot run the program: report then has the
       construct and its place, if the engine knows them. The program must outlive the run. */
    ludo_interp_status (*open)(const ludo_checked_program *program, void **out);

    /* Starts it: its constants, its extern items and its top level, in ch5 2.4's order. The
       host and the constants must outlive the run. */
    ludo_interp_status (*start)(void *run, const ludo_host *host,
                                const ludo_host_constants *constants);

    /* One call of the frame entry, against the input latched for it (ch6 6.8.1). After a
       FAULT the caller asks for no more, until a reload has gone well. */
    ludo_interp_status (*frame)(void *run, const ludo_frame_input *input);

    /* Puts a changed program in the place of the one that plays, between two frames, with
       `persist` kept (ch5 5), or is NULL for an engine that cannot. The run may have stopped on a
       FAULT, but only in a frame: a top level that did not end has left `persist` values that were
       never made. On OK the new program and
       constants take over what start and open said of the old ones, which may then go.
       After anything else the run is as it was, so that the old program plays on, and *why has
       the FAULT or the UNCHECKED, with its places in the new program, or a NULL code when there
       is nothing to tell. It is good until the next reload, as long as the new program is. */
    ludo_interp_status (*reload)(void *run, const ludo_checked_program *program,
                                 const ludo_host_constants *constants, ludo_diagnostic *why);

    /* After a reload that went well: what it could not keep of `persist`, by index from 0, and
       false past the last (ch5 5.7). Good until the next reload. NULL where reload is. */
    bool (*notice)(void *run, size_t index, ludo_diagnostic *out);

    /* What there is to tell of the FAULT (ch5 6.5.1) or the UNCHECKED that a member above has
       just given. It changes nothing the program can see, so it may be asked for again. What
       *out points at is the run's, and its places are in the program the run was opened with.
       False when there is nothing, or no memory for it. */
    bool (*report)(void *run, ludo_diagnostic *out);

    /* For the host, while it has a drawing call of the program's: that call, or 0 when there is
       none. */
    ludo_node_id (*host_call)(void *run);

    /* Gives the run back, however it ended. The program's host is still open. */
    void (*stop)(void *run);
} engine;

extern const engine interpreter;

/* What a run of the interpreter's has executed so far (ludo_interp_executed), or NULL before it
   is started. */
const bool *interpreter_executed(void *run);

/* In a file of its own, so that a build without the compiler leaves it out: the web's. */
extern const engine compiled;

#endif
