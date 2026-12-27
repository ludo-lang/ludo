/* Text being put together, for the printed forms and a refusal's message. The library may not
   call printf (docs/agents/c-standard.md). Private to src/compiler/. */
#ifndef LUDO_TEXT_OUT_H
#define LUDO_TEXT_OUT_H

#include "ludo_arena.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct text_out {
    ludo_arena *arena;
    char *text; /* ended by a NUL once anything was put */
    size_t length;
    size_t capacity;
    bool failed; /* no memory; what is put after it is dropped */
} text_out;

void ludo_put_bytes(text_out *out, const char *bytes, size_t length);
void ludo_put(text_out *out, const char *words);
void ludo_put_number(text_out *out, uint64_t number);
/* At least so many digits. */
void ludo_put_hex(text_out *out, uint64_t number, size_t digits);

#endif
