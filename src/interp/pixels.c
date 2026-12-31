#include "pixels.h"

#include "target.h"

static const char only_drawn_into[] =
    "`read_pixels` reads no target image, and no slice of one: only the graphics device has what "
    "is drawn there";
const char ludo_pixels_made_in_a_frame[] =
    "a pixel image is made before the first frame: make it at top level, and keep it in a "
    "`persist`";
const char ludo_pixels_none_to_write[] =
    "`get_pixels` takes only an image that `create_pixel_image` made, and no slice of one";
const char ludo_pixels_none_to_resize[] =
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

bool ludo_pixels_resize(const ludo_host *host, ludo_arena *arena, ludo_image_id image,
                        ludo_vec2 size, int32_t largest, const char **problem) {
    *problem = NULL;
    if (host->get_pixels(host->context, image) == NULL) {
        *problem = ludo_pixels_none_to_resize;
        return false;
    }
    if (!ludo_image_size_fits(size, largest)) {
        *problem = ludo_image_size_problem(arena, "a pixel image", size, largest);
        return false;
    }
    return host->resize_image(host->context, image, (int32_t)size.x, (int32_t)size.y);
}
