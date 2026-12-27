/* What runs a program for the runner. The interpreter is one; compiled code is to be
   another (ADR-0071). The runner, and the test that compares two runs, know no more of
   either than this. */
#ifndef LUDO_DRIVER_ENGINE_H
#define LUDO_DRIVER_ENGINE_H

#include "ludo_interp.h"

typedef struct engine {
    const char *name;

    /* Starts the program: its constants, its extern items and its top level, in ch5
       2.4's order. *out is the run, which every member below takes. It is set after a
       FAULT too, so that the fault can be read, and is NULL when there is no run to stop.
       The program, the host and the constants must outlive the run. */
    ludo_interp_status (*start)(const ludo_checked_program *program, const ludo_host *host,
                                const ludo_host_constants *constants, void **out);

    /* One call of the frame entry, against the input latched for it (ch6 6.8.1). After a
       FAULT the caller asks for no more. */
    ludo_interp_status (*frame)(void *run, const ludo_frame_input *input);

    /* The report of the FAULT that start or frame has just given (ch5 6.5.1). It changes
       nothing the program can see, so it may be asked for again. What *out points at is
       the run's, and its places are in the program the run was started with. False when
       there was no fault, or no memory for the report. */
    bool (*fault)(void *run, ludo_diagnostic *out);

    /* Gives the run back, however it ended. The program's host is still open. */
    void (*stop)(void *run);
} engine;

extern const engine interpreter;

#endif
