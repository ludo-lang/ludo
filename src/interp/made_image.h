/* Images that a program makes: pixel images (ch6 4.9.3.1) and target images (ch6 4.12.2). When one
   may be made, and of what size, is asserted here, whichever way the program runs. Private to
   src/interp/ and src/compiler/. */
#ifndef LUDO_MADE_IMAGE_H
#define LUDO_MADE_IMAGE_H

#include "ludo_interp.h"

typedef enum ludo_made_kind { LUDO_MADE_PIXEL_IMAGE, LUDO_MADE_TARGET_IMAGE } ludo_made_kind;

/* Whether an image of this kind may have the size. If not, what the assert says is in *problem, in
   the arena's memory; NULL when there is none. */
bool ludo_made_size_fits(const ludo_host_constants *constants, ludo_arena *arena,
                         ludo_made_kind kind, ludo_vec2 size, const char **problem);

/* One more. in_a_frame: a frame runs. NONE, with *problem as above, if it may not be, and with NULL
   there when there is no memory for it. */
ludo_image_id ludo_made_image(const ludo_host *host, const ludo_host_constants *constants,
                              ludo_arena *arena, ludo_made_kind kind, bool in_a_frame,
                              ludo_vec2 size, const char **problem);

#endif
