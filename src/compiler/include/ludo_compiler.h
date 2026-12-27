/* The keeper compiler's umbrella header (ADR-0071): a checked program becomes the
   instruction list, the list becomes x86-64 machine code in memory, and the code is run
   over the host interface that interp/ declares.

   Like the other libraries it does no input or output of its own. It compiles wherever C
   does, and so do its printed forms work; only ludo_compiled_open needs Linux on x86-64. */
#ifndef LUDO_COMPILER_H
#define LUDO_COMPILER_H

#include "ludo_interp.h"

/* Whether the machine code can run on this system and CPU. */
bool ludo_compiler_runs_here(void);

/* ---- One run of a program -------------------------------------------------------------- */

typedef struct ludo_compiled ludo_compiled;

/* Compiles a program that has no diagnostics. *out is set unless there was no memory for it,
   and must be closed. UNCHECKED when something the program can reach is not built yet:
   ludo_compiled_report then says what, and where. The program must outlive the run. */
ludo_interp_status ludo_compiled_open(const ludo_checked_program *program, ludo_compiled **out);

/* The constants and the top level, in ch5 2.4's order, once. The host and the constants must
   outlive the run. */
ludo_interp_status ludo_compiled_start(ludo_compiled *run, const ludo_host *host,
                                       const ludo_host_constants *constants);

/* One call of the frame entry. */
ludo_interp_status ludo_compiled_frame(ludo_compiled *run, const ludo_frame_input *input);

/* What stopped the run: a refusal of open's, or a fault's report (ch5 6.5.1). What *out points
   at is the run's. False when there is neither, or no memory. */
bool ludo_compiled_report(ludo_compiled *run, ludo_diagnostic *out);

void ludo_compiled_close(ludo_compiled *run);

/* ---- What a person debugging the compiler reads ------------------------------------------ */

typedef enum ludo_compiled_form {
    LUDO_COMPILED_LIST, /* the instruction list, under the source lines it came from */
    LUDO_COMPILED_CODE  /* the machine code's bytes, each run of them after its instruction */
} ludo_compiled_form;

/* The text is the arena's. UNCHECKED fills in *refusal. */
ludo_interp_status ludo_compiled_print(const ludo_checked_program *program, ludo_compiled_form form,
                                       ludo_arena *arena, const char **text, size_t *length,
                                       ludo_diagnostic *refusal);

#endif
