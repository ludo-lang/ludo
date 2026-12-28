/* How much of the C stack a run may take, so that calls without an end stop as a fault
   (ch5 6.5.1) and not where the system stops them. Private to src/interp/ and src/compiler/. */
#ifndef LUDO_STACK_H
#define LUDO_STACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The lowest address that the stack of this thread may grow to, by the limit that the system sets
   it now. NULL when it does not say. */
const void *ludo_stack_low(void);

/* Where a run that begins here has to stop. low is what ludo_stack_low gave. */
uintptr_t ludo_stack_end(const void *low);

/* Whether a call has to stop. nesting is how many expressions and statements are being
   evaluated, each inside the one before. */
bool ludo_stack_is_used_up(uintptr_t end, size_t nesting);

#endif
