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
       FAULT the caller asks for no more. */
    ludo_interp_status (*frame)(void *run, const ludo_frame_input *input);

    /* What there is to tell of the FAULT (ch5 6.5.1) or the UNCHECKED that a member above has
       just given. It changes nothing the program can see, so it may be asked for again. What
       *out points at is the run's, and its places are in the program the run was opened with.
       False when there is nothing, or no memory for it. */
    bool (*report)(void *run, ludo_diagnostic *out);

    /* Gives the run back, however it ended. The program's host is still open. */
    void (*stop)(void *run);
} engine;

extern const engine interpreter;

/* In a file of its own, so that a build without the compiler leaves it out: the web's. */
extern const engine compiled;

#endif
