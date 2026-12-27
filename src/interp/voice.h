/* The voice numbers that are bugs (ch6 5.7.8): `play` and `set` assert them before the host hears
   them, whichever way the program runs. Private to src/interp/ and src/compiler/. */
#ifndef LUDO_VOICE_H
#define LUDO_VOICE_H

#include "ludo_interp.h"

/* What the assert says, or NULL for a voice that may be heard. */
const char *ludo_voice_problem(const ludo_voice_desc *desc);
const char *ludo_patch_problem(const ludo_voice_patch *patch);

#endif
