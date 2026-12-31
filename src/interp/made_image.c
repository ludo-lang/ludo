#include "made_image.h"

#include "text.h"

#include <math.h>

static const struct {
    const char *name;
    const char *in_a_frame; /* what the assert says */
} kinds[] = {
    [LUDO_MADE_PIXEL_IMAGE] = {"a pixel image",
                               "a pixel image is made before the first frame: make it at top "
                               "level, and keep it in a `persist`"},
    [LUDO_MADE_TARGET_IMAGE] = {"a target image",
                                "a target image is made before the first frame: make it at top "
                                "level, and keep it in a `persist`"},
};

/* A NaN fails each comparison. */
static bool side_fits(float side, int32_t largest) {
    return side >= 1.0f && side <= (float)largest && floorf(side) == side;
}

bool ludo_made_size_fits(const ludo_host_constants *constants, ludo_arena *arena,
                         ludo_made_kind kind, ludo_vec2 size, const char **problem) {
    const int32_t largest = constants->largest_image;
    *problem = NULL;
    if (side_fits(size.x, largest) && side_fits(size.y, largest)) {
        return true;
    }
    ludo_text_builder out = {.arena = arena};
    const bool made =
        ludo_text_add_words(&out, kinds[kind].name) && ludo_text_add_words(&out, " of ") &&
        ludo_text_add_pixels(&out, size.x) && ludo_text_add_words(&out, " by ") &&
        ludo_text_add_pixels(&out, size.y) &&
        ludo_text_add_words(&out, ": each side must be a whole number of pixels, from 1 to ") &&
        ludo_text_add_pixels(&out, (float)largest) && ludo_text_add(&out, (const uint8_t *)"", 1);
    *problem = made ? (const char *)out.bytes : NULL;
    return false;
}

ludo_image_id ludo_made_image(const ludo_host *host, const ludo_host_constants *constants,
                              ludo_arena *arena, ludo_made_kind kind, bool in_a_frame,
                              ludo_vec2 size, const char **problem) {
    if (in_a_frame) {
        *problem = kinds[kind].in_a_frame;
        return LUDO_HANDLE_NONE;
    }
    if (!ludo_made_size_fits(constants, arena, kind, size, problem)) {
        return LUDO_HANDLE_NONE;
    }
    return (kind == LUDO_MADE_PIXEL_IMAGE ? host->create_pixel_image : host->create_target_image)(
        host->context, (int32_t)size.x, (int32_t)size.y);
}
