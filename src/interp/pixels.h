/* The pixels of an image as numbers (ch6 4.9.3, 4.9.13): the engines read them here, whichever way
   the program runs, and say the same of an image that has none to read or to write. Private to
   src/interp/ and src/compiler/. */
#ifndef LUDO_PIXELS_H
#define LUDO_PIXELS_H

#include "ludo_interp.h"

/* A copy, 0xAARRGGBB each, row after row from the top. NULL items is not a copy of none. */
typedef struct ludo_pixels {
    uint32_t *items;
    size_t count;
} ludo_pixels;

/* In the arena's memory. False when it has none, with *problem NULL, and for an image that cannot
   be read, with what the assert says. */
bool ludo_pixels_read(const ludo_host *host, ludo_arena *arena, ludo_image_id image,
                      ludo_pixels *out, const char **problem);

/* What the asserts say of pixel images. */
extern const char ludo_pixels_made_in_a_frame[];
extern const char ludo_pixels_none_to_write[];
extern const char ludo_pixels_none_to_resize[];

/* Another size for a pixel image (ch6 4.9.15). False as ludo_pixels_read is, and then the image is
   as it was. */
bool ludo_pixels_resize(const ludo_host *host, ludo_arena *arena, ludo_image_id image,
                        ludo_vec2 size, int32_t largest, const char **problem);

#endif
