#include "pixels.h"

static const char only_drawn_into[] =
    "`read_pixels` reads no target image, and no slice of one: only the graphics device has what "
    "is drawn there";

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
