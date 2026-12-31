/* What is under `$.` (ch6), as four tables: the types and the fields of its
   structs, which are in ludo_frontend.h, and the constants and the calls. A name
   in none of them is not built yet, so what adds one adds a row. Private to
   src/frontend/. */
#ifndef LUDO_FACADES_H
#define LUDO_FACADES_H

#include "ludo_frontend.h"

/* The constants under `$.` (ch5 9.2, ch6 4.4.2). */
typedef struct facade_value_row {
    const char *module;
    const char *name;
    ludo_signature_type type;
} facade_value_row;
extern const facade_value_row ludo_facade_values[];
extern const size_t ludo_facade_value_count;

/* Every call under `$.` that is checked today: its path after the root, what
   the evaluator is told, and its signature. A row is the whole of what a call
   needs here, unless a clause says where it may be written. */
typedef struct facade_call_row {
    const char *module; /* NULL for a name in the root itself */
    const char *name;
    ludo_ref_kind ref;
    uint32_t index; /* with FACADE: the ludo_facade_call */
    ludo_signature_type result;
    ludo_signature_type yields; /* what a FALLIBLE result holds, or {0} for nothing */
    ludo_signature_type params[4];
    size_t count;
    size_t optional; /* how many of the last parameters have a default */
    bool marked;     /* the first parameter is a `!` one. A view that a call without it returns is
                        the host's, lent to look at (ch6 4.9.13.2, 8.6.1) */
    bool in_frame;   /* top level may not: it reads the latch (ch6 6.8.2.1), or it draws
                        (ch5 2.7). check_early.c */
} facade_call_row;
extern const facade_call_row ludo_facade_calls[];
extern const size_t ludo_facade_call_count;

/* Its row. NULL where the bootstrap has none. */
const facade_call_row *ludo_facade_row(uint32_t call);

#endif
