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

/* The most bytes that a report has of an assert's or a panic's message (ch6 12.2.9). */
enum { FAULT_TEXT_MAX = 512 };

typedef struct fault_state {
    ludo_fault kind;
    ludo_node_id node;
    ludo_node_id message; /* the literal an assert's or a panic's came from, or 0 */
    const char *reason;   /* the message of a call under `$.` that asserts, or NULL */
    bool has_text;        /* the message was worked out, and is in text */
    char text[FAULT_TEXT_MAX + 1];
    ludo_node_id callee;       /* the function that a call could not start */
    ludo_token_kind operation; /* of the arithmetic kinds */
    ludo_fault_value values[FAULT_VALUE_MAX];
    size_t value_count;
    fault_call *calls; /* innermost first */
    size_t call_count;
    size_t call_capacity;
} fault_state;

/* The message as the bytes are now, which the program may write over before the report is made. */
void ludo_fault_keep_text(fault_state *fault, const uint8_t *bytes, size_t count);

/* False when there is no memory. What *out points at is the arena's. */
bool ludo_fault_diagnose(const ludo_checked_program *program, const ludo_host_constants *constants,
                         const fault_state *fault, uint64_t frame, ludo_arena *arena,
                         ludo_diagnostic *out);

#endif
