/* What a constant expression of integers is worth, where the compiler has to know: an
   `#align(n)`, whose value the checker does not publish. Private to src/compiler/. */
#ifndef LUDO_CONSTANT_H
#define LUDO_CONSTANT_H

#include "ludo_frontend.h"

/* False for what is no such constant. */
bool ludo_constant_integer(const ludo_checked_program *program, ludo_node_id id, uint64_t *value);

/* The n of a declared type's `#align(n)`, or 0 when it has none. False when it has one that is not
   known. */
bool ludo_declared_align(const ludo_checked_program *program, ludo_node_id decl, uint64_t *n);

#endif
