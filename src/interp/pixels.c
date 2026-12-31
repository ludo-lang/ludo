#include "pixels.h"

#include "made_image.h"

static const char only_drawn_into[] =
    "`read_pixels` reads no target image, and no slice of one: only the graphics device has what "
    "is drawn there";
const char ludo_pixels_none_to_write[] =
    "`get_pixels` takes only an image that `create_pixel_image` made, and no slice of one";
const char ludo_pixels_none_to_decode_into[] =
    "`decode_image` takes only an image that `create_pixel_image` made, and no slice of one";
static const char none_to_resize[] =
    "`resize_image` takes only an image that `create_pixel_image` made, and no slice of one";

bool ludo_pixels_read(const ludo_host *host, ludo_arena *arena, ludo_image_id image,
                      ludo_pixels *out, const char **problem) {
    const ludo_vec2 size = host->image_size(host->context, image);
    const size_t count = (size_t)size.x * (size_t)size.y;
    *problem = NULL;
    *out = (ludo_pixels){.items = ludo_arena_alloc(arena, (count + 1) * sizeof(uint32_t)),
                         .count = count};
    if (out->items == NULL) {
        return false;
    }
    if (!host->read_pixels(host->context, image, out->items)) {
        *problem = only_drawn_into;
        return false;
    }
    return true;
}

bool ludo_pixels_resize(const ludo_host *host, const ludo_host_constants *constants,
                        ludo_arena *arena, ludo_image_id image, ludo_vec2 size,
                        const char **problem) {
    if (!ludo_made_size_fits(constants, arena, LUDO_MADE_PIXEL_IMAGE, size, problem)) {
        return false;
    }
    const ludo_resized done =
        host->resize_image(host->context, image, (int32_t)size.x, (int32_t)size.y);
    *problem = done == LUDO_RESIZED_NO_PIXEL_IMAGE ? none_to_resize : NULL;
    return done == LUDO_RESIZED;
}
