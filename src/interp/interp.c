#include "ludo_interp.h"

#include <string.h>

const char *ludo_interp_version(void) { return "0.0.0-prototype"; }

/* Every member is required (#133). A NULL member would otherwise mean "no-op",
   which puts a branch on every draw call and pre-decides #134 in favour of
   zeros-and-defaults without arguing for it.

   The list is mirrored by LUDO_HOST_ENTRY_POINT_COUNT's assertion in the
   header: adding a member without touching this function breaks the build. */
ludo_host_status ludo_host_check(const ludo_host *host) {
    if (host == NULL) {
        return LUDO_HOST_ERR_INCOMPLETE;
    }
    if (host->set_camera == NULL || host->fill_rect == NULL || host->fill_ellipse == NULL ||
        host->stroke_rect == NULL || host->stroke_line == NULL || host->fill_text == NULL ||
        host->stroke_ellipse == NULL || host->fill_triangle == NULL ||
        host->stroke_triangle == NULL || host->stroke_sprite == NULL || host->fill_sprite == NULL ||
        host->measure_text == NULL || host->image_size == NULL || host->slice_image == NULL ||
        host->read_pixels == NULL || host->image_version == NULL ||
        host->create_pixel_image == NULL || host->get_pixels == NULL ||
        host->resize_image == NULL || host->decode_image == NULL || host->image_behind == NULL ||
        host->create_target_image == NULL || host->draw_into == NULL ||
        host->draws_itself == NULL || host->play == NULL || host->stop == NULL ||
        host->stop_all == NULL || host->voice_is_live == NULL || host->set_voice == NULL ||
        host->audio_cursor == NULL || host->set_render_scale == NULL ||
        host->set_cursor_visible == NULL || host->request_pointer_lock == NULL ||
        host->release_pointer_lock == NULL || host->set_keyboard_player == NULL ||
        host->storage_write == NULL || host->storage_read == NULL || host->list_files == NULL ||
        host->listed_file == NULL || host->read_file == NULL || host->write_file == NULL ||
        host->file_version == NULL || host->delete_file == NULL || host->rename_file == NULL ||
        host->print == NULL) {
        return LUDO_HOST_ERR_INCOMPLETE;
    }
    return LUDO_HOST_OK;
}

ludo_host_status ludo_constants_check(const ludo_host_constants *constants) {
    if (constants == NULL) {
        return LUDO_HOST_ERR_INCOMPLETE;
    }
    if (constants->screen == LUDO_HANDLE_NONE || constants->default_font == LUDO_HANDLE_NONE) {
        return LUDO_HOST_ERR_INCOMPLETE;
    }
    if (constants->sample_rate <= 0 || constants->largest_image <= 0) {
        return LUDO_HOST_ERR_INCOMPLETE;
    }
    if ((constants->image_count > 0 && constants->images == NULL) ||
        (constants->storage_slot_count > 0 && constants->storage_slots == NULL)) {
        return LUDO_HOST_ERR_INCOMPLETE;
    }
    return LUDO_HOST_OK;
}

/* Linear scans. The binding tables hold one entry per declared asset in one
   program, and ch5 8.1 fixes every name at compile time, so the count is small
   and known before the program runs. */
ludo_text_metrics ludo_measure_text(const ludo_text_desc *desc) {
    size_t characters = 0;
    for (size_t at = 0; at < desc->text_len; characters++) {
        (void)ludo_utf8_decode(desc->text, desc->text_len, &at);
    }
    const float advance = (float)characters * desc->font_size / 2.0f;
    return (ludo_text_metrics){
        .advance = advance,
        .bounds = {.position = {desc->position.x - desc->anchor.x * advance,
                                desc->position.y - desc->anchor.y * desc->font_size},
                   .size = {advance, desc->font_size}}};
}

ludo_image_id ludo_image_by_name(const ludo_host_constants *constants, const char *name) {
    if (constants == NULL || name == NULL) {
        return LUDO_HANDLE_NONE;
    }
    for (size_t i = 0; i < constants->image_count; i++) {
        if (strcmp(constants->images[i].name, name) == 0) {
            return constants->images[i].id;
        }
    }
    return LUDO_HANDLE_NONE;
}

ludo_storage_id ludo_storage_by_name(const ludo_host_constants *constants, const char *name) {
    if (constants == NULL || name == NULL) {
        return LUDO_HANDLE_NONE;
    }
    for (size_t i = 0; i < constants->storage_slot_count; i++) {
        if (strcmp(constants->storage_slots[i].name, name) == 0) {
            return constants->storage_slots[i].id;
        }
    }
    return LUDO_HANDLE_NONE;
}

/* The bindings a host resolved from the declarations carry the node; one that a
   caller wrote by hand names an item of the entry file. */
static bool binds(const ludo_checked_program *program, ludo_node_id item, ludo_node_id decl,
                  const char *name) {
    if (decl != 0) {
        return decl == item;
    }
    size_t length = 0;
    const char *text = ludo_program_text(program, item, &length);
    return ludo_program_module(program, item) == &program->modules[program->module_count - 1] &&
           strlen(name) == length && memcmp(name, text, length) == 0;
}

ludo_image_id ludo_image_of(const ludo_host_constants *constants,
                            const ludo_checked_program *program, ludo_node_id item) {
    for (size_t i = 0; i < constants->image_count; i++) {
        if (binds(program, item, constants->images[i].decl, constants->images[i].name)) {
            return constants->images[i].id;
        }
    }
    return LUDO_HANDLE_NONE;
}

ludo_storage_id ludo_storage_of(const ludo_host_constants *constants,
                                const ludo_checked_program *program, ludo_node_id item) {
    for (size_t i = 0; i < constants->storage_slot_count; i++) {
        if (binds(program, item, constants->storage_slots[i].decl,
                  constants->storage_slots[i].name)) {
            return constants->storage_slots[i].id;
        }
    }
    return LUDO_HANDLE_NONE;
}

static ludo_file_status part_status(const uint8_t *part, size_t len) {
    if (len == 2 && part[0] == '.' && part[1] == '.') {
        return LUDO_FILE_OUTSIDE;
    }
    if (len == 0 || (len == 1 && part[0] == '.') || memchr(part, 0, len) != NULL) {
        return LUDO_FILE_MISSING;
    }
    return LUDO_FILE_OK;
}

ludo_file_status ludo_file_path_status(const uint8_t *path, size_t len) {
    if (len != 0 && path[0] == '/') {
        return LUDO_FILE_OUTSIDE;
    }
    ludo_file_status worst = LUDO_FILE_OK;
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i < len && path[i] != '/') {
            continue;
        }
        const ludo_file_status part = part_status(path + start, i - start);
        if (part == LUDO_FILE_OUTSIDE) {
            return part;
        }
        if (part != LUDO_FILE_OK) {
            worst = part;
        }
        start = i + 1;
    }
    return worst;
}

/* ch6 7.11 and 7.12, and ch8 P15's vector. Clamp first, then round: the grid is
   defined inside the range, so rounding an out-of-range argument first would ask
   what the nearest sixteenth to -1.0 is, which the clause does not answer.

   0.5f then truncating is the round-half-away-from-zero the vector wants, and
   the value is non-negative by the time it is reached, so no sign case. */
float ludo_quantise_render_scale(float scale) {
    float steps;

    if (!(scale >= LUDO_RENDER_SCALE_MIN)) {
        /* Written as a negated >= so that a NaN argument lands here rather than
           travelling on: ch6 7.12 says clamp, never fault. */
        return LUDO_RENDER_SCALE_MIN;
    }
    if (scale >= LUDO_RENDER_SCALE_MAX) {
        return LUDO_RENDER_SCALE_MAX;
    }

    steps = (float)(int)(scale * (float)LUDO_RENDER_SCALE_STEPS + 0.5f);
    return steps / (float)LUDO_RENDER_SCALE_STEPS;
}

/* ch6 6.4.5: an absent device is present and idle. A player index outside the
   four slots is the same observation, so it reads idle rather than faulting. */
static const ludo_player_input *slot(const ludo_frame_input *input, int player) {
    static const ludo_player_input idle = {0};
    if (input == NULL || player < 0 || player >= LUDO_PLAYER_COUNT) {
        return &idle;
    }
    return &input->players[player];
}

/* The enum's underlying type is the implementation's choice, so the range check
   is written against int rather than against the enum. */
static bool held(uint16_t mask, ludo_button button) {
    int ordinal = (int)button;
    if (ordinal < 0 || ordinal >= (int)LUDO_BUTTON_COUNT) {
        return false;
    }
    return (mask & (uint16_t)(1u << (unsigned)ordinal)) != 0u;
}

const char *ludo_keyboard_player_problem(int player) {
    return player >= 0 && player < LUDO_PLAYER_COUNT ? NULL
                                                     : "the keyboard's player must be 0 to 3";
}

ludo_vec2 ludo_input_direction_left(const ludo_frame_input *input, int player) {
    return slot(input, player)->direction_left;
}

ludo_vec2 ludo_input_direction_right(const ludo_frame_input *input, int player) {
    return slot(input, player)->direction_right;
}

bool ludo_input_button_down(const ludo_frame_input *input, ludo_button button, int player) {
    return held(slot(input, player)->down, button);
}

bool ludo_input_button_pressed(const ludo_frame_input *input, ludo_button button, int player) {
    return held(slot(input, player)->pressed, button);
}

bool ludo_input_button_released(const ludo_frame_input *input, ludo_button button, int player) {
    return held(slot(input, player)->released, button);
}

bool ludo_input_connected(const ludo_frame_input *input, int player) {
    return slot(input, player)->connected;
}

bool ludo_input_gamepad_present(const ludo_frame_input *input, int player) {
    return slot(input, player)->gamepad;
}

static bool key_in(const bool *keys, ludo_key key) {
    int index = (int)key;
    return index >= 0 && index < (int)LUDO_KEY_COUNT && keys[index];
}

bool ludo_input_key_down(const ludo_frame_input *input, ludo_key key) {
    return input != NULL && key_in(input->keys.down, key);
}

bool ludo_input_key_pressed(const ludo_frame_input *input, ludo_key key) {
    return input != NULL && key_in(input->keys.pressed, key);
}

bool ludo_input_key_released(const ludo_frame_input *input, ludo_key key) {
    return input != NULL && key_in(input->keys.released, key);
}

static bool pointer_in(uint8_t mask, ludo_pointer_button button) {
    int index = (int)button;
    return index >= 0 && index < (int)LUDO_POINTER_BUTTON_COUNT &&
           (mask & (1u << (unsigned)index)) != 0u;
}

bool ludo_input_pointer_down(const ludo_frame_input *input, ludo_pointer_button button) {
    return input != NULL && pointer_in(input->pointer.down, button);
}

bool ludo_input_pointer_pressed(const ludo_frame_input *input, ludo_pointer_button button) {
    return input != NULL && pointer_in(input->pointer.pressed, button);
}

bool ludo_input_pointer_released(const ludo_frame_input *input, ludo_pointer_button button) {
    return input != NULL && pointer_in(input->pointer.released, button);
}

bool ludo_input_any_pressed(const ludo_frame_input *input) {
    if (input == NULL) {
        return false;
    }
    for (size_t i = 0; i < LUDO_KEY_COUNT; i++) {
        if (input->keys.pressed[i]) {
            return true;
        }
    }
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        if (input->players[i].pad_pressed != 0) {
            return true;
        }
    }
    return input->pointer.pressed != 0;
}

const uint8_t *ludo_input_text(const ludo_frame_input *input, size_t *length) {
    const bool typed = input != NULL && input->text != NULL;
    *length = typed ? input->text_length : 0;
    return typed ? input->text : (const uint8_t *)"";
}
