/* What generated code needs of the system: memory that holds it, written first and run afterwards
   and never open to both at once, and where its stack ends. The one place that knows whether this
   system can run what the generator makes.
   Private to src/compiler/. */
#ifndef LUDO_CODE_MEMORY_H
#define LUDO_CODE_MEMORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct code_memory {
    uint8_t *bytes;
    size_t size;
} code_memory;

bool ludo_code_memory_supported(void);

/* A copy of the bytes that can be run, and no longer written. False when the system gives no
   such memory. */
bool ludo_code_memory_make(const uint8_t *bytes, size_t size, code_memory *out);
void ludo_code_memory_free(code_memory *memory);

/* The lowest address that the stack of this thread may grow to, by the limit that the system sets
   it now. NULL when it does not say. */
const void *ludo_stack_low(void);

#endif
