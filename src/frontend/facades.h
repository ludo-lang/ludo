/* What is under `$.` (ch6), as four tables: the types, the fields of its
   structs, the constants and the calls. A name in none of them is not built yet,
   so what adds one adds a row. Private to src/frontend/. */
#ifndef LUDO_FACADES_H
#define LUDO_FACADES_H

#include "ludo_frontend.h"

/* A type a facade's signature names: a fixed kind, a FACADE or DISTINCT whose
   `of` is a ludo_facade_type, an EXTERN whose `of` is its class, a FALLIBLE
   that yields nothing or the error set `of`, an OPTIONAL view of the fixed
   `of`, or another kind over it. */
typedef struct signature_type {
    ludo_type_kind kind;
    uint32_t of;
} signature_type;

typedef struct facade_type_row {
    const char *module; /* NULL in the prelude, "" in the root itself */
    const char *name;
    const char *const *variants; /* or NULL; in the order of the host's enum (ludo_interp.h) */
    uint32_t required;           /* a struct's fields: those a literal writes, */
    uint32_t defaulted;          /* and those it may leave out */
    ludo_type_kind base;         /* a quantity's (ch6 3.7.1) */
    bool open;                   /* the spec gives it more fields than are built */
} facade_type_row;
extern const facade_type_row ludo_facade_types[LUDO_FACADE_TYPE_COUNT];

/* A VoicePatch's fields are these, each made optional (ch6 5.2.5). */
typedef struct facade_field_row {
    const char *name;
    signature_type type;
} facade_field_row;
extern const facade_field_row ludo_facade_fields[LUDO_FIELD_COUNT];

/* The constants under `$.` (ch5 9.2, ch6 4.4.2). */
typedef struct facade_value_row {
    const char *module;
    const char *name;
    signature_type type;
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
    signature_type result;
    signature_type params[4];
    size_t count;
    size_t optional; /* how many of the last parameters have a default */
    bool marked;     /* the first parameter is a `!` one */
} facade_call_row;
extern const facade_call_row ludo_facade_calls[];
extern const size_t ludo_facade_call_count;

#endif
