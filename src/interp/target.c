#include "target.h"

const char ludo_target_none_behind[] =
    "only an image that `create_target_image` made can be drawn into, and no slice of one";
const char ludo_target_into_itself[] = "a target image, or a slice of it, is drawn into itself";

void ludo_targets_begin(ludo_targets *targets, const ludo_host_constants *constants) {
    targets->screen = (ludo_target_view){.target = constants->screen,
                                         .size = constants->canvas_size,
                                         .camera = ludo_camera_identity(constants->canvas_size)};
    targets->count = 0;
}

ludo_target_view *ludo_target_of(ludo_targets *targets, ludo_target_id target) {
    for (size_t i = 0; i < targets->count; i++) {
        if (targets->items[i].target == target) {
            return &targets->items[i];
        }
    }
    return &targets->screen;
}

bool ludo_targets_add(ludo_targets *targets, ludo_arena *arena, ludo_target_id target,
                      ludo_vec2 size) {
    if (ludo_target_of(targets, target) != &targets->screen) {
        return true;
    }
    ludo_target_view *items =
        ludo_arena_grow(arena, targets->items, targets->count, &targets->capacity, sizeof *items);
    if (items == NULL) {
        return false;
    }
    targets->items = items;
    items[targets->count++] =
        (ludo_target_view){.target = target, .size = size, .camera = ludo_camera_identity(size)};
    return true;
}
