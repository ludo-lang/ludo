/* Which parts an image has (ch6 4.9.8.1): `slice_image` asserts it before the host hears, whichever
   way the program runs. Private to src/interp/ and src/compiler/. */
#ifndef LUDO_SLICE_H
#define LUDO_SLICE_H

#include "ludo_interp.h"

/* image: its size in pixels. */
bool ludo_slice_fits(ludo_vec2 image, const ludo_rect *region);
/* What the assert says of one that does not. The arena's; NULL when there is no memory. */
const char *ludo_slice_problem(ludo_arena *arena, ludo_vec2 image, const ludo_rect *region);

#endif
