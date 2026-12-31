/* Target images (ch6 4.12): which there are, and what each target of a frame shows. The engines
   assert here before the host hears, whichever way the program runs. Private to src/interp/ and
   src/compiler/, and to the recorder of their tests (driver/tests/compare.c). */
#ifndef LUDO_TARGET_H
#define LUDO_TARGET_H

#include "ludo_interp.h"

/* What the asserts say. */
extern const char ludo_target_made_in_a_frame[];
extern const char ludo_target_none_behind[];
extern const char ludo_target_into_itself[];

/* Of an image that a program makes, a pixel image too (ch6 4.9.3.1). largest: the host's limit, in
   pixels. */
bool ludo_image_size_fits(ludo_vec2 size, int32_t largest);
/* What the assert says of one that does not. kind: "a target image". The arena's; NULL when there
   is no memory. */
const char *ludo_image_size_problem(ludo_arena *arena, const char *kind, ludo_vec2 size,
                                    int32_t largest);

/* What one target shows, in this frame so far. */
typedef struct ludo_target_view {
    ludo_target_id target;
    ludo_vec2 size; /* the canvas, or the picture in its own pixels */
    ludo_camera camera;
} ludo_target_view;

/* The targets that a frame has. {0} before the first. */
typedef struct ludo_targets {
    ludo_target_view screen;
    ludo_target_view *items; /* the target images that were drawn into */
    size_t count;
    size_t capacity;
} ludo_targets;

/* A frame begins: every camera is the identity (ch5 3.8), and only the screen is there. */
void ludo_targets_begin(ludo_targets *targets, const ludo_host_constants *constants);
/* One more, unless it is there already, with its camera. False when there is no memory. */
bool ludo_targets_add(ludo_targets *targets, ludo_arena *arena, ludo_target_id target,
                      ludo_vec2 size);
/* No Target outlives its frame (ch5 3.7), so the one asked for is always there. */
ludo_target_view *ludo_target_of(ludo_targets *targets, ludo_target_id target);

#endif
