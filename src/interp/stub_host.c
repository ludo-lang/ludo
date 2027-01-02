/* The stub host (#134).
 *
 * A complete ludo_host that answers out of a table of constants, so that #49's
 * hole-finder can run reference.ludo with no window and still reach the
 * branches an input-conditional program takes. What it answers, and why it is a
 * table rather than a scripted trace, is argued in ludo_interp.h.
 *
 * It is its own translation unit rather than a few lines in a test file
 * because the hole-finder is a real consumer: the moment the stub takes a
 * table it has an interface, and driver/ links it for a headless run.
 */
#include "ludo_interp.h"

#include <string.h>

#include "ludo_arena.h"

/* ---------------------------------------------------------------------- */
/* The tables                                                              */
/* ---------------------------------------------------------------------- */

/* Designated initialisers throughout: every field these tables leave out is
   deliberately zero, and spelling out a zero would hide which ones are the
   answer and which ones are the absence of a question. */

const ludo_stub_answers ludo_stub_answers_quiet = {
    .name = "quiet",
    /* ch6 7.11's floor, not 0.0: below the grid is a number no conforming host
       can report, and the false branch does not need an illegal answer to be
       taken. */
    .frame = {.render_scale = LUDO_RENDER_SCALE_MIN},
    .storage_write_status = LUDO_HOST_OK,
};

/* active and oversize differ in exactly one field, and a static initialiser
   cannot say so: a const object is not a constant expression in C, so oversize
   cannot be written as "active, but". Spelling the shared fields twice is how
   that silently drifts -- edit active's render_scale and oversize stops
   tracking it -- so the shared part is named once here.

   An object-like macro, not a function: there is no function that can appear on
   the right of a static initialiser, which is why the standard's ban on
   macros-that-should-be-functions does not reach this one. */
#define LUDO_STUB_ACTIVE_INPUT                                                                     \
    {                                                                                              \
        .players =                                                                                 \
            {                                                                                      \
                /* Slot 0 only. ch6 6.4.5 makes the other three present and                        \
                   idle, which is a state worth having in every run rather than                    \
                   a fourth table. */                                                              \
                [0] =                                                                              \
                    {                                                                              \
                        .direction_left = {.x = 1.0f, .y = 0.0f},                                  \
                        .down = 1u << LUDO_BUTTON_ONE,                                             \
                        .pressed = 1u << LUDO_BUTTON_ONE,                                          \
                        .released = 1u << LUDO_BUTTON_TWO,                                         \
                        .connected = true,                                                         \
                        .gamepad = true,                                                           \
                    },                                                                             \
            }, /* A legal grid value above reference.ludo's 0.5 threshold, so the frame            \
                  that reads it calls set_render_scale and the next frame reads the                \
                  quantised result back. */                                                        \
        .keys = {.down = {[LUDO_KEY_SPACE] = true, [LUDO_KEY_INTL_YEN] = true},                    \
                 .pressed = {[LUDO_KEY_SPACE] = true},                                             \
                 .released = {[LUDO_KEY_END_KEY] = true}},                                         \
        .text = (const uint8_t *)"+\xC3\xA9", /* e with an acute accent */                         \
        .text_length = 3,                                                                          \
        .pointer = {.position = {.x = 320.5f, .y = -8.0f}, /* in the bar above the canvas */       \
                    .scroll = {.x = -1.0f, .y = 2.5f},                                             \
                    .motion = {.x = 3.25f, .y = -4.0f},                                            \
                    .down = 1u << LUDO_POINTER_LEFT,                                               \
                    .pressed = 1u << LUDO_POINTER_LEFT,                                            \
                    .released = 1u << LUDO_POINTER_RIGHT},                                         \
        .source = LUDO_SOURCE_MOUSE,                                                               \
        .render_scale = 0.75f,                                                                     \
        .now_seconds = 1.5,                                                                        \
    }

#define LUDO_STUB_ACTIVE_METRICS                                                                   \
    {                                                                                              \
        .advance = 24.0f,                                                                          \
        .bounds = {.position = {.x = 0.0f, .y = -12.0f}, .size = {.x = 24.0f, .y = 16.0f}},        \
    }

static const uint8_t stored[] = {1, 2, 3, 4};

const ludo_stub_answers ludo_stub_answers_active = {
    .name = "active",
    .frame = LUDO_STUB_ACTIVE_INPUT,
    .text_metrics = LUDO_STUB_ACTIVE_METRICS,
    .audio_cursor_step = 800u, /* one frame at 48 kHz, near enough */
    .storage_write_status = LUDO_HOST_OK,
    .grants_lock = true,
    .voices_last = true,
    .storage_bytes = stored,
    .storage_length = sizeof stored,
};

/* Deliberately not a fourth independent axis: the point is the rescue tail, not
   a new input state, so it is active with one field changed and it says so by
   sharing active's. */
const ludo_stub_answers ludo_stub_answers_oversize = {
    .name = "oversize",
    .frame = LUDO_STUB_ACTIVE_INPUT,
    .text_metrics = LUDO_STUB_ACTIVE_METRICS,
    .audio_cursor_step = 800u,
    .storage_write_status = LUDO_HOST_ERR_OVERSIZE,
    .grants_lock = true,
    .voices_last = true,
    .storage_bytes = stored,
    .storage_length = sizeof stored,
};

const ludo_stub_answers *const ludo_stub_tables[LUDO_STUB_TABLE_COUNT] = {
    &ludo_stub_answers_quiet,
    &ludo_stub_answers_active,
    &ludo_stub_answers_oversize,
};

/* ---------------------------------------------------------------------- */
/* The entry points                                                        */
/* ---------------------------------------------------------------------- */

/* The camera, the ten drawing calls, and the two writes that report nothing. A real host
   draws; this one has no window, and #134's coverage question is answered by
   #139's execution bits rather than by anything recorded here. */
static void stub_set_camera(void *context, ludo_target_id target, const ludo_camera *camera) {
    (void)context;
    (void)target;
    (void)camera;
}

static void stub_fill_rect(void *context, ludo_target_id target, const ludo_rect_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_fill_ellipse(void *context, ludo_target_id target, const ludo_ellipse_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_stroke_rect(void *context, ludo_target_id target,
                             const ludo_rect_stroke_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_stroke_line(void *context, ludo_target_id target, const ludo_line_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_stroke_ellipse(void *context, ludo_target_id target,
                                const ludo_ellipse_stroke_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_fill_triangle(void *context, ludo_target_id target,
                               const ludo_triangle_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_stroke_triangle(void *context, ludo_target_id target,
                                 const ludo_triangle_stroke_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_fill_text(void *context, ludo_target_id target, const ludo_text_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_fill_sprite(void *context, ludo_target_id target, const ludo_sprite_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_stroke_sprite(void *context, ludo_target_id target,
                               const ludo_sprite_stroke_desc *desc) {
    (void)context;
    (void)target;
    (void)desc;
}

static void stub_stop(void *context, ludo_voice_id voice) {
    (void)context;
    (void)voice;
}

static void stub_stop_all(void *context) { (void)context; }

static void stub_set_voice(void *context, ludo_voice_id voice, const ludo_voice_patch *patch) {
    (void)context;
    (void)voice;
    (void)patch;
}

/* The entry points that answer with something. ludo_stub_host is the only thing
   that ever sets host->context, and it always sets it to the state it was given,
   so a NULL here means a caller wired the vtable by hand; each one answers as
   the quiet table would rather than dereferencing it. */
static ludo_stub_state *state_of(void *context) { return (ludo_stub_state *)context; }

static ludo_text_metrics stub_measure_text(void *context, const ludo_text_desc *desc) {
    ludo_stub_state *state = state_of(context);
    ludo_text_metrics none = {0};
    (void)desc;
    if (state == NULL) {
        return none;
    }
    /* ch6 4.8.1 makes it pure and takes the same descriptor fill_text does, so
       a table answer is a constant rather than a measurement: what is measured
       is what is drawn only in the sense that neither one looks at the text. */
    return state->answers.text_metrics;
}

/* A target image, whose target has the same number. No declared image has this bit, and a slice
   has another. */
#define TARGET_BIT 0x40000000u

static const ludo_vec2 *target_image_of(const ludo_stub_state *state, ludo_image_id image) {
    const uint32_t index = image & ~TARGET_BIT;
    return state != NULL && (image & TARGET_BIT) != 0 && index < state->target_images.count
               ? &state->target_images.sizes[index]
               : NULL;
}

static ludo_image_id stub_create_target_image(void *context, int32_t width, int32_t height) {
    ludo_stub_state *state = state_of(context);
    ludo_vec2 *sizes =
        state != NULL && state->memory != NULL
            ? ludo_arena_grow(state->memory, state->target_images.sizes, state->target_images.count,
                              &state->target_images.capacity, sizeof *sizes)
            : NULL;
    if (sizes == NULL) {
        return LUDO_HANDLE_NONE;
    }
    state->target_images.sizes = sizes;
    sizes[state->target_images.count] = (ludo_vec2){(float)width, (float)height};
    return TARGET_BIT | (ludo_image_id)state->target_images.count++;
}

static ludo_target_id stub_draw_into(void *context, ludo_image_id image) {
    return target_image_of(state_of(context), image) != NULL ? image : LUDO_HANDLE_NONE;
}

static ludo_image_id stub_image_behind(void *context, ludo_image_id image) {
    const ludo_stub_state *state = state_of(context);
    const ludo_slice *part = state != NULL ? ludo_slice_of(&state->slices, image) : NULL;
    return part != NULL ? part->image : image;
}

static bool stub_draws_itself(void *context, ludo_target_id target, ludo_image_id image) {
    return target == stub_image_behind(context, image) &&
           target_image_of(state_of(context), target) != NULL;
}

/* No other image has this bit. */
#define PIXELS_BIT LUDO_STUB_PIXEL_IMAGE

static ludo_stub_pixel_image *pixel_image_of(const ludo_stub_state *state, ludo_image_id image) {
    const uint32_t index = image & ~PIXELS_BIT;
    return state != NULL && (image & PIXELS_BIT) != 0 && index < state->pixel_images.count
               ? &state->pixel_images.items[index]
               : NULL;
}

/* What another size leaves behind stays in the memory, so a view of it is good for the run. */
static ludo_resized stub_resize_image(void *context, ludo_image_id image, int32_t width,
                                      int32_t height) {
    ludo_stub_state *state = state_of(context);
    ludo_stub_pixel_image *it = pixel_image_of(state, image);
    if (it == NULL) {
        return LUDO_RESIZED_NO_PIXEL_IMAGE;
    }
    const size_t bytes = (size_t)width * (size_t)height * sizeof(uint32_t);
    uint32_t *pixels = ludo_arena_alloc(state->memory, bytes);
    if (pixels == NULL) {
        return LUDO_RESIZED_NO_MEMORY;
    }
    memset(pixels, 0, bytes);
    *it = (ludo_stub_pixel_image){.width = width, .height = height, .pixels = pixels};
    return LUDO_RESIZED;
}

/* No PNG: a letter, `P`, and a byte each for the width, the height and what every pixel is. After
   an `L` it is too large. */
static ludo_decode_status stub_decode_image(void *context, ludo_image_id image,
                                            const uint8_t *bytes, size_t len) {
    if (pixel_image_of(state_of(context), image) == NULL) {
        return LUDO_DECODE_NO_PIXEL_IMAGE;
    }
    if (len > 0 && bytes[0] == 'L') {
        return LUDO_DECODE_OVERSIZE;
    }
    if (len != 4 || bytes[0] != 'P' || bytes[1] == 0 || bytes[2] == 0) {
        return LUDO_DECODE_MALFORMED;
    }
    if (stub_resize_image(context, image, bytes[1], bytes[2]) != LUDO_RESIZED) {
        return LUDO_DECODE_NO_MEMORY;
    }
    uint32_t *pixels = pixel_image_of(state_of(context), image)->pixels;
    for (size_t i = 0; i < (size_t)bytes[1] * bytes[2]; i++) {
        pixels[i] = bytes[3];
    }
    return LUDO_DECODE_OK;
}

static ludo_image_id stub_create_pixel_image(void *context, int32_t width, int32_t height) {
    ludo_stub_state *state = state_of(context);
    ludo_stub_pixel_image *made =
        state != NULL && state->memory != NULL
            ? ludo_arena_grow(state->memory, state->pixel_images.items, state->pixel_images.count,
                              &state->pixel_images.capacity, sizeof *made)
            : NULL;
    if (made == NULL) {
        return LUDO_HANDLE_NONE;
    }
    state->pixel_images.items = made;
    const ludo_image_id image = PIXELS_BIT | (ludo_image_id)state->pixel_images.count++;
    if (stub_resize_image(context, image, width, height) != LUDO_RESIZED) {
        state->pixel_images.count--;
        return LUDO_HANDLE_NONE;
    }
    return image;
}

static uint32_t *stub_get_pixels(void *context, ludo_image_id image) {
    const ludo_stub_pixel_image *it = pixel_image_of(state_of(context), image);
    return it != NULL ? it->pixels : NULL;
}

/* Every whole image that no program made is the same size. */
static ludo_vec2 stub_image_size(void *context, ludo_image_id image) {
    const ludo_stub_state *state = state_of(context);
    const ludo_slice *part = state != NULL ? ludo_slice_of(&state->slices, image) : NULL;
    if (part != NULL) {
        return (ludo_vec2){(float)part->width, (float)part->height};
    }
    const ludo_vec2 *made = target_image_of(state, image);
    if (made != NULL) {
        return *made;
    }
    const ludo_stub_pixel_image *own = pixel_image_of(state, image);
    if (own != NULL) {
        return (ludo_vec2){(float)own->width, (float)own->height};
    }
    return state != NULL && state->answers.image_size.x > 0.0f ? state->answers.image_size
                                                               : (ludo_vec2){64.0f, 64.0f};
}

static ludo_image_id stub_slice_image(void *context, ludo_image_id image, const ludo_rect *region) {
    ludo_stub_state *state = state_of(context);
    return state != NULL && state->memory != NULL
               ? ludo_slices_add(&state->slices, state->memory, image, region)
               : LUDO_HANDLE_NONE;
}

/* A pixel image's, as the program wrote them; what is outside is 0. Each pixel of any other says
   which image it is of, and where: 0xIIYYYXXX. */
static bool stub_read_pixels(void *context, ludo_image_id image, uint32_t *out) {
    const ludo_stub_state *state = state_of(context);
    const ludo_slice *part = state != NULL ? ludo_slice_of(&state->slices, image) : NULL;
    const ludo_image_id whole = stub_image_behind(context, image);
    const ludo_stub_pixel_image *own = pixel_image_of(state, whole);
    if (target_image_of(state, whole) != NULL) {
        return false;
    }
    const ludo_vec2 size = stub_image_size(context, image);
    const uint32_t left = part != NULL ? (uint32_t)part->x : 0;
    const uint32_t top = part != NULL ? (uint32_t)part->y : 0;
    for (uint32_t y = 0; y < (uint32_t)size.y; y++) {
        for (uint32_t x = 0; x < (uint32_t)size.x; x++) {
            const uint32_t across = left + x;
            const uint32_t down = top + y;
            if (own == NULL) {
                *out++ = whole << 24 | down << 12 | across;
            } else {
                const bool there = across < (uint32_t)own->width && down < (uint32_t)own->height;
                *out++ = there ? own->pixels[down * (uint32_t)own->width + across] : 0;
            }
        }
    }
    return true;
}

static uint32_t stub_image_version(void *context, ludo_image_id image) {
    (void)context;
    (void)image;
    return 1; /* no file is ever edited */
}

/* ch6 5.1's play returns a Voice, and ch6 5.1.3 leaves no cap to exhaust, so it
   never reports absence -- and LUDO_HANDLE_NONE is never one a host mints. A
   counter, not a voice registry. */
static ludo_voice_id stub_play(void *context, const ludo_voice_desc *desc) {
    ludo_stub_state *state = state_of(context);
    (void)desc;
    if (state == NULL) {
        return LUDO_HANDLE_NONE + 1u;
    }
    state->next_handle++;
    return state->next_handle;
}

static bool stub_voice_is_live(void *context, ludo_voice_id voice) {
    const ludo_stub_state *state = state_of(context);
    (void)voice;
    return state != NULL && state->answers.voices_last;
}

/* ch6 5.2.6 makes it SampleFrames; ch6 5.2.7 is what converts it, and takes the
   rate as an argument so a stale-rate division is unspellable. */
static uint64_t stub_audio_cursor(void *context) {
    ludo_stub_state *state = state_of(context);
    if (state == NULL) {
        return 0u;
    }
    return state->frame * state->answers.audio_cursor_step;
}

/* ch6 7.9: a preference the program may set. ch6 7.11: the getter returns the
   QUANTISED value, never the argument -- thirteen legal values on a sixteenth
   grid -- and ch6 7.12 clamps out of range rather than faulting. The grid is
   real and normative, so the stub applies it through the shared quantiser every
   host uses; writing the argument back verbatim would implement the one
   behaviour the clause names and forbids. Writing it into the latch is what
   lets a two-frame run observe that instead of a comment claiming it. */
static void stub_set_render_scale(void *context, float scale) {
    ludo_stub_state *state = state_of(context);
    if (state != NULL) {
        state->answers.frame.render_scale = ludo_quantise_render_scale(scale);
    }
}

static void stub_set_cursor_visible(void *context, bool visible) {
    ludo_stub_state *state = state_of(context);
    if (state != NULL) {
        state->answers.frame.pointer.cursor_hidden = !visible;
    }
}

static void stub_request_pointer_lock(void *context) {
    ludo_stub_state *state = state_of(context);
    if (state != NULL) {
        state->answers.frame.pointer.locked = state->answers.grants_lock;
    }
}

static void stub_release_pointer_lock(void *context) {
    ludo_stub_state *state = state_of(context);
    if (state != NULL) {
        state->answers.frame.pointer.locked = false;
    }
}

/* A table says what each player holds, whatever holds it, so there is no keyboard to move. */
static void stub_set_keyboard_player(void *context, int player) {
    (void)context;
    (void)player;
}

struct ludo_stub_slot {
    ludo_stub_slot *next;
    ludo_storage_id id;
    uint8_t *bytes;
    size_t length;
    size_t capacity;
};

static ludo_stub_slot *stub_slot(const ludo_stub_state *state, ludo_storage_id id) {
    ludo_stub_slot *it = state->slots;
    while (it != NULL && it->id != id) {
        it = it->next;
    }
    return it;
}

/* False when there is no memory for it. */
static bool stub_keep(ludo_stub_state *state, ludo_storage_id id, const uint8_t *bytes,
                      size_t len) {
    ludo_stub_slot *it = stub_slot(state, id);
    if (it == NULL) {
        it = ludo_arena_alloc(state->memory, sizeof *it);
        if (it == NULL) {
            return false;
        }
        *it = (ludo_stub_slot){.next = state->slots, .id = id};
        state->slots = it;
    }
    if (it->bytes == NULL || len > it->capacity) {
        size_t capacity = len > it->capacity * 2 ? len : it->capacity * 2;
        uint8_t *room = ludo_arena_alloc(state->memory, capacity + 1);
        if (room == NULL) {
            return false;
        }
        it->bytes = room;
        it->capacity = capacity;
    }
    if (len != 0) {
        memcpy(it->bytes, bytes, len);
    }
    it->length = len;
    return true;
}

static ludo_host_status stub_storage_write(void *context, ludo_storage_id slot,
                                           const uint8_t *bytes, size_t len) {
    ludo_stub_state *state = state_of(context);
    if (state == NULL) {
        return LUDO_HOST_OK;
    }
    if (state->answers.storage_write_status == LUDO_HOST_OK && state->memory != NULL) {
        (void)stub_keep(state, slot, bytes, len); /* ch6 8.11: the program never learns */
    }
    /* The status is the table's, not a size comparison: ch6 8.10's limit is the
       host's business and a stub that picked a byte count would be legislating
       one. */
    return state->answers.storage_write_status;
}

static bool stub_storage_read(void *context, ludo_storage_id slot, const uint8_t **bytes,
                              size_t *len) {
    const ludo_stub_state *state = state_of(context);
    if (state == NULL) {
        return false;
    }
    const ludo_stub_slot *kept = stub_slot(state, slot);
    *bytes = kept != NULL ? kept->bytes : state->answers.storage_bytes;
    *len = kept != NULL ? kept->length : state->answers.storage_length;
    return *bytes != NULL;
}

struct ludo_stub_file {
    ludo_stub_file *next;
    const char *path;
    const uint8_t *bytes;
    size_t length;
    uint64_t version;
};

/* Where the file is linked from, or where it would be. */
static ludo_stub_file **stub_file_place(ludo_stub_folder *folder, const char *path) {
    ludo_stub_file **place = &folder->files;
    while (*place != NULL && strcmp((*place)->path, path) < 0) {
        place = &(*place)->next;
    }
    return place;
}

static bool is_file(const ludo_stub_file *file, const char *path) {
    return file != NULL && strcmp(file->path, path) == 0;
}

bool ludo_stub_folder_put(ludo_stub_folder *folder, const char *path, const char *bytes,
                          size_t len) {
    ludo_stub_file **place = stub_file_place(folder, path);
    const bool exists = is_file(*place, path);
    ludo_stub_file *file = ludo_arena_alloc(&folder->memory, sizeof *file);
    char *name = ludo_arena_alloc(&folder->memory, strlen(path) + 1);
    uint8_t *copy = ludo_arena_alloc(&folder->memory, len + 1);
    if (file == NULL || name == NULL || copy == NULL) {
        return false;
    }
    memcpy(name, path, strlen(path) + 1);
    if (len != 0) {
        memcpy(copy, bytes, len);
    }
    *file = (ludo_stub_file){.next = exists ? (*place)->next : *place,
                             .path = name,
                             .bytes = copy,
                             .length = len,
                             .version = ++folder->changes};
    *place = file;
    return true;
}

void ludo_stub_folder_remove(ludo_stub_folder *folder, const char *path) {
    ludo_stub_file **place = stub_file_place(folder, path);
    if (is_file(*place, path)) {
        *place = (*place)->next;
    }
}

void ludo_stub_folder_destroy(ludo_stub_folder *folder) {
    ludo_arena_destroy(&folder->memory);
    *folder = (ludo_stub_folder){0};
}

static bool is_dotted(const char *path) { return path[0] == '.' || strstr(path, "/.") != NULL; }

static ludo_file_status stub_list_files(void *context, ludo_folder_id id, size_t *count) {
    const ludo_stub_state *state = state_of(context);
    ludo_stub_folder *folder = state != NULL ? state->folder : NULL;
    (void)id;
    *count = 0;
    if (folder == NULL) {
        return LUDO_FILE_OK;
    }
    if (folder->failing != LUDO_FILE_OK) {
        return folder->failing;
    }
    size_t found = 0;
    for (const ludo_stub_file *it = folder->files; it != NULL; it = it->next) {
        if (is_dotted(it->path)) {
            continue;
        }
        const char **listed = ludo_arena_grow(&folder->memory, folder->listed, found,
                                              &folder->listed_capacity, sizeof *listed);
        if (listed == NULL) {
            return LUDO_FILE_NO_MEMORY;
        }
        folder->listed = listed;
        listed[found++] = it->path;
    }
    folder->listed_count = found;
    *count = found;
    return LUDO_FILE_OK;
}

static size_t stub_listed_file(void *context, ludo_folder_id id, size_t index, const uint8_t **path,
                               size_t *len) {
    const ludo_stub_state *state = state_of(context);
    const ludo_stub_folder *folder = state != NULL ? state->folder : NULL;
    (void)id;
    if (folder == NULL) {
        return 0;
    }
    if (index < folder->listed_count) {
        *path = (const uint8_t *)folder->listed[index];
        *len = strlen(folder->listed[index]);
    }
    return folder->listed_count;
}

/* The file at the path, or why there is none for this call. */
static ludo_file_status stub_find_file(void *context, const uint8_t *path, size_t path_len,
                                       const ludo_stub_file **file) {
    const ludo_stub_state *state = state_of(context);
    const ludo_stub_folder *folder = state != NULL ? state->folder : NULL;
    const ludo_file_status status = ludo_file_path_status(path, path_len);
    if (status != LUDO_FILE_OK) {
        return status;
    }
    if (folder == NULL) {
        return LUDO_FILE_MISSING;
    }
    if (folder->failing != LUDO_FILE_OK) {
        return folder->failing;
    }
    for (const ludo_stub_file *it = folder->files; it != NULL; it = it->next) {
        if (strlen(it->path) == path_len && memcmp(it->path, path, path_len) == 0) {
            *file = it;
            return LUDO_FILE_OK;
        }
    }
    return LUDO_FILE_MISSING;
}

static ludo_file_status stub_read_file(void *context, ludo_folder_id id, const uint8_t *path,
                                       size_t path_len, const uint8_t **bytes, size_t *len) {
    const ludo_stub_file *file = NULL;
    const ludo_file_status status = stub_find_file(context, path, path_len, &file);
    (void)id;
    if (status == LUDO_FILE_OK) {
        *bytes = file->bytes;
        *len = file->length;
    }
    return status;
}

static ludo_file_status stub_file_version(void *context, ludo_folder_id id, const uint8_t *path,
                                          size_t path_len, uint64_t *version) {
    const ludo_stub_file *file = NULL;
    const ludo_file_status status = stub_find_file(context, path, path_len, &file);
    (void)id;
    if (status == LUDO_FILE_OK) {
        *version = file->version;
    }
    return status;
}

/* Whether one of the two is a folder in the other's path. */
static bool is_in_the_way(const char *path, const char *other) {
    const size_t length = strlen(path);
    return strncmp(path, other, length) == 0 && other[length] == '/';
}

static ludo_file_status stub_write_file(void *context, ludo_folder_id id, const uint8_t *path,
                                        size_t path_len, const uint8_t *bytes, size_t len) {
    const ludo_stub_state *state = state_of(context);
    ludo_stub_folder *folder = state != NULL ? state->folder : NULL;
    const ludo_file_status status = ludo_file_path_status(path, path_len);
    (void)id;
    if (status != LUDO_FILE_OK) {
        return status;
    }
    if (folder == NULL) {
        return LUDO_FILE_FAILED; /* nowhere to keep it */
    }
    if (folder->failing != LUDO_FILE_OK) {
        return folder->failing;
    }
    if (folder->failing_writes != LUDO_FILE_OK) {
        return folder->failing_writes;
    }
    char *name = ludo_arena_text(&folder->memory, (const char *)path, path_len);
    if (name == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    for (const ludo_stub_file *it = folder->files; it != NULL; it = it->next) {
        if (is_in_the_way(it->path, name) || is_in_the_way(name, it->path)) {
            return LUDO_FILE_FAILED;
        }
    }
    return ludo_stub_folder_put(folder, name, (const char *)bytes, len) ? LUDO_FILE_OK
                                                                        : LUDO_FILE_NO_MEMORY;
}

static ludo_file_status stub_delete_file(void *context, ludo_folder_id id, const uint8_t *path,
                                         size_t path_len) {
    const ludo_stub_file *file = NULL;
    const ludo_file_status status = stub_find_file(context, path, path_len, &file);
    (void)id;
    if (status != LUDO_FILE_OK) {
        return status;
    }
    ludo_stub_folder *folder = state_of(context)->folder;
    if (folder->failing_deletes != LUDO_FILE_OK) {
        return folder->failing_deletes;
    }
    ludo_stub_folder_remove(folder, file->path);
    return LUDO_FILE_OK;
}

static ludo_file_status stub_rename_file(void *context, ludo_folder_id id, const uint8_t *path,
                                         size_t path_len, const uint8_t *to, size_t to_len) {
    const ludo_stub_file *file = NULL;
    ludo_file_status status = stub_find_file(context, path, path_len, &file);
    (void)id;
    if (status == LUDO_FILE_OK) {
        status = ludo_file_path_status(to, to_len);
    }
    if (status != LUDO_FILE_OK) {
        return status;
    }
    ludo_stub_folder *folder = state_of(context)->folder;
    if (folder->failing_renames != LUDO_FILE_OK) {
        return folder->failing_renames;
    }
    char *name = ludo_arena_text(&folder->memory, (const char *)to, to_len);
    if (name == NULL) {
        return LUDO_FILE_NO_MEMORY;
    }
    for (const ludo_stub_file *it = folder->files; it != NULL; it = it->next) {
        if (is_file(it, name) || is_in_the_way(it->path, name) || is_in_the_way(name, it->path)) {
            return LUDO_FILE_FAILED;
        }
    }
    if (!ludo_stub_folder_put(folder, name, (const char *)file->bytes, file->length)) {
        return LUDO_FILE_NO_MEMORY;
    }
    ludo_stub_folder_remove(folder, file->path);
    return LUDO_FILE_OK;
}

/* Discarded: a headless run is read for what it executed, and #139's report is
   already on the output this would interleave with. */
static void stub_print(void *context, const uint8_t *bytes, size_t len) {
    (void)context;
    (void)bytes;
    (void)len;
}

/* ---------------------------------------------------------------------- */
/* Wiring                                                                  */
/* ---------------------------------------------------------------------- */

void ludo_stub_host(ludo_stub_state *state, ludo_host *host, const ludo_stub_answers *answers) {
    if (state == NULL || host == NULL) {
        return;
    }

    state->answers = (answers != NULL) ? *answers : ludo_stub_answers_quiet;
    state->frame = 0u;
    state->next_handle = LUDO_HANDLE_NONE;
    state->memory = NULL;
    state->slots = NULL;
    state->slices = (ludo_slices){0};
    state->target_images = (ludo_stub_target_images){0};
    state->pixel_images = (ludo_stub_pixel_images){0};
    state->folder = NULL;

    /* The list ludo_host_check re-lists and LUDO_HOST_ENTRY_POINT_COUNT
       guards. A member added to the vtable breaks the static assertion, which
       sends its author here. */
    host->context = state;
    host->set_camera = stub_set_camera;
    host->fill_rect = stub_fill_rect;
    host->fill_ellipse = stub_fill_ellipse;
    host->stroke_rect = stub_stroke_rect;
    host->stroke_line = stub_stroke_line;
    host->stroke_ellipse = stub_stroke_ellipse;
    host->fill_triangle = stub_fill_triangle;
    host->stroke_triangle = stub_stroke_triangle;
    host->stroke_sprite = stub_stroke_sprite;
    host->fill_text = stub_fill_text;
    host->fill_sprite = stub_fill_sprite;
    host->measure_text = stub_measure_text;
    host->image_size = stub_image_size;
    host->slice_image = stub_slice_image;
    host->read_pixels = stub_read_pixels;
    host->image_version = stub_image_version;
    host->create_pixel_image = stub_create_pixel_image;
    host->get_pixels = stub_get_pixels;
    host->resize_image = stub_resize_image;
    host->decode_image = stub_decode_image;
    host->image_behind = stub_image_behind;
    host->create_target_image = stub_create_target_image;
    host->draw_into = stub_draw_into;
    host->draws_itself = stub_draws_itself;
    host->play = stub_play;
    host->stop = stub_stop;
    host->stop_all = stub_stop_all;
    host->voice_is_live = stub_voice_is_live;
    host->set_voice = stub_set_voice;
    host->audio_cursor = stub_audio_cursor;
    host->set_render_scale = stub_set_render_scale;
    host->set_cursor_visible = stub_set_cursor_visible;
    host->request_pointer_lock = stub_request_pointer_lock;
    host->release_pointer_lock = stub_release_pointer_lock;
    host->set_keyboard_player = stub_set_keyboard_player;
    host->storage_write = stub_storage_write;
    host->storage_read = stub_storage_read;
    host->list_files = stub_list_files;
    host->listed_file = stub_listed_file;
    host->read_file = stub_read_file;
    host->write_file = stub_write_file;
    host->file_version = stub_file_version;
    host->delete_file = stub_delete_file;
    host->rename_file = stub_rename_file;
    host->print = stub_print;
}

void ludo_stub_constants(ludo_host_constants *constants) {
    if (constants == NULL) {
        return;
    }

    constants->canvas_size.x = LUDO_CANVAS_WIDTH;
    constants->canvas_size.y = LUDO_CANVAS_HEIGHT;
    constants->style = LUDO_STYLE_CRISP; /* the caller's too: ludo_program_style */
    constants->default_font = 1u;
    constants->debug_image = 2u;
    constants->screen = 3u;
    constants->sample_rate = 48000;
    constants->largest_image = 4096;
    constants->failing_allocation = 0u; /* every one has memory */

    /* The caller's, from the program's declarations. */
    constants->images = NULL;
    constants->image_count = 0u;
    constants->storage_slots = NULL;
    constants->storage_slot_count = 0u;
    constants->folder = 1u; /* for a program that declares one */
}

const ludo_frame_input *ludo_stub_frame(const ludo_stub_state *state) {
    static const ludo_frame_input idle = {0};
    if (state == NULL) {
        return &idle;
    }
    return &state->answers.frame;
}

void ludo_stub_next_frame(ludo_stub_state *state) {
    if (state != NULL) {
        state->frame++;
    }
}
