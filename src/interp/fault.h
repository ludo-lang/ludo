/* What a fault leaves behind, and the report made of it (ch5 6.5.1). Private to
   src/interp/ and src/compiler/, whose runs report alike. */
#ifndef LUDO_FAULT_H
#define LUDO_FAULT_H

#include "ludo_arena.h"
#include "ludo_interp.h"

typedef struct fault_call {
    ludo_node_id node;
    ludo_node_id callee; /* the function's declaration */
} fault_call;

/* The most a kind has: a slice's two bounds and the length. */
enum { FAULT_VALUE_MAX = 3 };

typedef struct fault_state {
    ludo_fault kind;
    ludo_node_id node;
    ludo_node_id message;      /* the literal an assert's or a panic's came from, or 0 */
    const char *reason;        /* where message is 0: a text that is no literal's, or NULL */
    ludo_node_id callee;       /* the function that a call could not start */
    ludo_token_kind operation; /* of the arithmetic kinds */
    ludo_fault_value values[FAULT_VALUE_MAX];
    size_t value_count;
    fault_call *calls; /* innermost first */
    size_t call_count;
    size_t call_capacity;
} fault_state;

/* False when there is no memory. What *out points at is the arena's. */
bool ludo_fault_diagnose(const ludo_checked_program *program, const ludo_host_constants *constants,
                         const fault_state *fault, uint64_t frame, ludo_arena *arena,
                         ludo_diagnostic *out);

#endif
