/* The voice numbers that are bugs (ch6 5.7.8): `play` and `set` assert them before the host hears
   them, whichever way the program runs. Private to src/interp/ and src/compiler/. */
#ifndef LUDO_VOICE_H
#define LUDO_VOICE_H

#include "ludo_interp.h"

/* What a voice's literal leaves out of its filter (ch6 5.2.8.1): a resonance of 1 / sqrt(2) has no
   peak. */
#define LUDO_DEFAULT_CUTOFF 1000.0f
#define LUDO_DEFAULT_RESONANCE 0.70710677f

/* What the assert says, or NULL for a voice that may be heard, at this many frames a second. */
const char *ludo_voice_problem(const ludo_voice_desc *desc, int32_t sample_rate);
const char *ludo_patch_problem(const ludo_voice_patch *patch, int32_t sample_rate);

#endif
