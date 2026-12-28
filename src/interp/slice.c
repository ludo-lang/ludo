#include "slice.h"

#include "text.h"

#include <math.h>
#include <string.h>

/* ---- Which parts there are ---------------------------------------------------------- */

/* A NaN fails each comparison. No image is so large that an f32 rounds a pixel of it. */
static bool inside(ludo_vec2 image, const ludo_rect *it) {
    return it->position.x >= 0.0f && it->position.y >= 0.0f && it->size.x >= 0.0f &&
           it->size.y >= 0.0f && it->position.x + it->size.x <= image.x &&
           it->position.y + it->size.y <= image.y;
}

static bool whole(ludo_vec2 it) { return floorf(it.x) == it.x && floorf(it.y) == it.y; }

bool ludo_slice_fits(ludo_vec2 image, const ludo_rect *region) {
    return inside(image, region) && whole(region->position) && whole(region->size);
}

static bool add(ludo_text_builder *out, const char *words) {
    return ludo_text_add(out, (const uint8_t *)words, strlen(words));
}

/* As `format` writes it, without the `.0` of a whole one. */
static bool add_number(ludo_text_builder *out, float value) {
    uint8_t digits[LUDO_TEXT_NUMBER_MAX];
    size_t count = ludo_text_float((double)value, true, digits);
    if (count > 2 && memcmp(digits + count - 2, ".0", 2) == 0) {
        count -= 2;
    }
    return ludo_text_add(out, digits, count);
}

static bool add_pair(ludo_text_builder *out, ludo_vec2 it, const char *between) {
    return add_number(out, it.x) && add(out, between) && add_number(out, it.y);
}

const char *ludo_slice_problem(ludo_arena *arena, ludo_vec2 image, const ludo_rect *region) {
    ludo_text_builder out = {.arena = arena};
    bool made = add(&out, "the region at (") && add_pair(&out, region->position, ", ") &&
                add(&out, "), ") && add_pair(&out, region->size, " by ");
    if (inside(image, region)) {
        made = made && add(&out, ", is not of whole pixels");
    } else {
        made = made && add(&out, ", is not all inside the image, which is ") &&
               add_pair(&out, image, " by ");
    }
    return made && ludo_text_add(&out, (const uint8_t *)"", 1) ? (const char *)out.bytes : NULL;
}

/* ---- The ones a host keeps ----------------------------------------------------------- */

#define SLICE_BIT 0x80000000u

const ludo_slice *ludo_slice_of(const ludo_slices *slices, ludo_image_id image) {
    const uint32_t index = image & ~SLICE_BIT;
    return (image & SLICE_BIT) != 0 && index < slices->count ? &slices->items[index] : NULL;
}

/* Where it is in places, or the free one where it goes. */
static size_t place_of(const ludo_slices *slices, const ludo_slice *it) {
    const uint32_t numbers[] = {it->image, (uint32_t)it->x, (uint32_t)it->y, (uint32_t)it->width,
                                (uint32_t)it->height};
    uint64_t hash = 14695981039346656037u;
    for (size_t i = 0; i < sizeof numbers / sizeof numbers[0]; i++) {
        hash = (hash ^ numbers[i]) * 1099511628211u;
    }
    size_t at = (size_t)((hash ^ (hash >> 32)) % slices->place_count);
    while (slices->places[at] != 0) {
        const ludo_slice *other = &slices->items[slices->places[at] - 1];
        if (other->image == it->image && other->x == it->x && other->y == it->y &&
            other->width == it->width && other->height == it->height) {
            break;
        }
        at = (at + 1) % slices->place_count;
    }
    return at;
}

/* Keeps at least half of the places free. */
static bool make_places(ludo_slices *slices, ludo_arena *arena) {
    if (slices->count * 2 < slices->place_count) {
        return true;
    }
    const size_t count = slices->place_count != 0 ? slices->place_count * 2 : 64;
    uint32_t *places = ludo_arena_alloc(arena, count * sizeof *places);
    if (places == NULL) {
        return false;
    }
    memset(places, 0, count * sizeof *places);
    slices->places = places;
    slices->place_count = count;
    for (size_t i = 0; i < slices->count; i++) {
        places[place_of(slices, &slices->items[i])] = (uint32_t)i + 1;
    }
    return true;
}

ludo_image_id ludo_slices_add(ludo_slices *slices, ludo_arena *arena, ludo_image_id image,
                              const ludo_rect *region) {
    ludo_slice it = {.image = image,
                     .x = (int32_t)region->position.x,
                     .y = (int32_t)region->position.y,
                     .width = (int32_t)region->size.x,
                     .height = (int32_t)region->size.y};
    const ludo_slice *of = ludo_slice_of(slices, image);
    if (of != NULL) {
        it.image = of->image;
        it.x += of->x;
        it.y += of->y;
    }
    if (!make_places(slices, arena)) {
        return LUDO_HANDLE_NONE;
    }
    const size_t at = place_of(slices, &it);
    if (slices->places[at] == 0) {
        ludo_slice *items =
            ludo_arena_grow(arena, slices->items, slices->count, &slices->capacity, sizeof *items);
        if (items == NULL) {
            return LUDO_HANDLE_NONE;
        }
        slices->items = items;
        items[slices->count++] = it;
        slices->places[at] = (uint32_t)slices->count;
    }
    return SLICE_BIT | (slices->places[at] - 1);
}
