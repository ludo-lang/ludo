/* The host's calls (ch6), from values as compiled code has them. */
#include "interp/camera.h"
#include "interp/made_image.h"
#include "interp/pixels.h"
#include "interp/slice.h"
#include "interp/voice.h"
#include "run.h"
#include "support.h"

bool ludo_support_screen(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->constants->screen;
    return true;
}

bool ludo_support_canvas_size(ludo_compiled *run, uint64_t *cells) {
    *(ludo_vec2 *)ludo_cell_address(cells[0]) = run->constants->canvas_size;
    return true;
}

bool ludo_support_canvas_centre(ludo_compiled *run, uint64_t *cells) {
    *(ludo_vec2 *)ludo_cell_address(cells[0]) =
        ludo_camera_identity(run->constants->canvas_size).position;
    return true;
}

bool ludo_support_print(ludo_compiled *run, uint64_t *cells) {
    const support_view *text = ludo_cell_address(cells[0]);
    run->host->print(run->host->context, text->items, (size_t)text->count);
    return true;
}

bool ludo_support_default_font(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->constants->default_font;
    return true;
}

bool ludo_support_debug_image(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->constants->debug_image;
    return true;
}

bool ludo_support_declared(ludo_compiled *run, uint64_t *cells) {
    const ludo_checked_program *program = run->build->list.checked;
    const ludo_node_id item = (ludo_node_id)cells[0];
    const ludo_extern_class class_id = program->types[program->facts[item].type].extern_class;
    cells[0] = class_id == LUDO_EXTERN_IMAGE    ? ludo_image_of(run->constants, program, item)
               : class_id == LUDO_EXTERN_FOLDER ? run->constants->folder
                                                : ludo_storage_of(run->constants, program, item);
    return true;
}

static bool is_a_bug(ludo_compiled *run, uint64_t node, const char *problem) {
    const fault_state found = {
        .kind = LUDO_FAULT_ASSERT, .node = (ludo_node_id)node, .reason = problem};
    ludo_run_fault(run, &found);
    return false;
}

/* ---- Drawing (ch6 4) -------------------------------------------------------------------- */

/* Each has the call's node last, so that what the host cannot draw has a place (#171). */

static ludo_paint host_paint(support_paint paint) {
    if (paint.kind == LUDO_PAINT_TEXTURE) {
        return (ludo_paint){.kind = LUDO_PAINT_TEXTURE,
                            .texture = {.image = paint.value, .mapping = LUDO_MAPPING_STRETCH}};
    }
    return (ludo_paint){.kind = LUDO_PAINT_COLOR,
                        .color = {.r = (uint8_t)(paint.value & 0xFFu),
                                  .g = (uint8_t)((paint.value >> 8u) & 0xFFu),
                                  .b = (uint8_t)((paint.value >> 16u) & 0xFFu),
                                  .a = (uint8_t)((paint.value >> 24u) & 0xFFu)}};
}

bool ludo_support_fill_rect(ludo_compiled *run, uint64_t *cells) {
    const support_rect_desc *of = ludo_cell_address(cells[1]);
    const ludo_rect_desc desc = {.position = of->position,
                                 .size = of->size,
                                 .paint = host_paint(of->paint),
                                 .blend = (ludo_blend)of->blend};
    run->host_call = (ludo_node_id)cells[2];
    run->host->fill_rect(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_fill_ellipse(ludo_compiled *run, uint64_t *cells) {
    const support_rect_desc *of = ludo_cell_address(cells[1]);
    const ludo_ellipse_desc desc = {.position = of->position,
                                    .size = of->size,
                                    .paint = host_paint(of->paint),
                                    .blend = (ludo_blend)of->blend};
    run->host_call = (ludo_node_id)cells[2];
    run->host->fill_ellipse(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_stroke_rect(ludo_compiled *run, uint64_t *cells) {
    const support_rect_stroke_desc *of = ludo_cell_address(cells[1]);
    const ludo_rect_stroke_desc desc = {.position = of->position,
                                        .size = of->size,
                                        .thickness = of->thickness,
                                        .paint = host_paint(of->paint),
                                        .blend = (ludo_blend)of->blend};
    run->host_call = (ludo_node_id)cells[2];
    run->host->stroke_rect(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_stroke_line(ludo_compiled *run, uint64_t *cells) {
    const support_line_desc *of = ludo_cell_address(cells[1]);
    const ludo_line_desc desc = {.point_a = of->point_a,
                                 .point_b = of->point_b,
                                 .thickness = of->thickness,
                                 .paint = host_paint(of->paint),
                                 .blend = (ludo_blend)of->blend};
    run->host_call = (ludo_node_id)cells[2];
    run->host->stroke_line(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_stroke_ellipse(ludo_compiled *run, uint64_t *cells) {
    const support_rect_stroke_desc *of = ludo_cell_address(cells[1]);
    const ludo_ellipse_stroke_desc desc = {.position = of->position,
                                           .size = of->size,
                                           .thickness = of->thickness,
                                           .paint = host_paint(of->paint),
                                           .blend = (ludo_blend)of->blend};
    run->host_call = (ludo_node_id)cells[2];
    run->host->stroke_ellipse(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_fill_triangle(ludo_compiled *run, uint64_t *cells) {
    const support_triangle_desc *of = ludo_cell_address(cells[1]);
    const ludo_triangle_desc desc = {.point_a = of->point_a,
                                     .point_b = of->point_b,
                                     .point_c = of->point_c,
                                     .paint = host_paint(of->paint),
                                     .blend = (ludo_blend)of->blend};
    run->host_call = (ludo_node_id)cells[2];
    run->host->fill_triangle(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_stroke_triangle(ludo_compiled *run, uint64_t *cells) {
    const support_triangle_stroke_desc *of = ludo_cell_address(cells[1]);
    const ludo_triangle_stroke_desc desc = {.point_a = of->point_a,
                                            .point_b = of->point_b,
                                            .point_c = of->point_c,
                                            .thickness = of->thickness,
                                            .paint = host_paint(of->paint),
                                            .blend = (ludo_blend)of->blend};
    run->host_call = (ludo_node_id)cells[2];
    run->host->stroke_triangle(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

/* ch6 4.12.5: raises the fault for an image that is drawn into the picture that it is, or is a
   part of. */
static bool refused_in_itself(ludo_compiled *run, uint64_t target, ludo_image_id image,
                              uint64_t node) {
    return run->host->draws_itself(run->host->context, (ludo_target_id)target, image) &&
           !is_a_bug(run, node, ludo_target_into_itself);
}

bool ludo_support_fill_sprite(ludo_compiled *run, uint64_t *cells) {
    const support_sprite_desc *of = ludo_cell_address(cells[1]);
    const ludo_sprite_desc desc = {.image = of->image,
                                   .position = of->position,
                                   .size = of->size,
                                   .anchor = of->anchor,
                                   .rotation_anchor = of->rotation_anchor,
                                   .angle = of->angle,
                                   .flip_horizontal = of->flip_horizontal,
                                   .flip_vertical = of->flip_vertical,
                                   .paint = host_paint(of->paint),
                                   .blend = (ludo_blend)of->blend};
    if (refused_in_itself(run, cells[0], desc.image, cells[2])) {
        return false;
    }
    run->host_call = (ludo_node_id)cells[2];
    run->host->fill_sprite(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_stroke_sprite(ludo_compiled *run, uint64_t *cells) {
    const support_sprite_stroke_desc *of = ludo_cell_address(cells[1]);
    const ludo_sprite_stroke_desc desc = {.sprite = {.image = of->image,
                                                     .position = of->position,
                                                     .size = of->size,
                                                     .anchor = of->anchor,
                                                     .rotation_anchor = of->rotation_anchor,
                                                     .angle = of->angle,
                                                     .flip_horizontal = of->flip_horizontal,
                                                     .flip_vertical = of->flip_vertical,
                                                     .paint = host_paint(of->paint),
                                                     .blend = (ludo_blend)of->blend},
                                          .thickness = of->thickness};
    if (refused_in_itself(run, cells[0], desc.sprite.image, cells[2])) {
        return false;
    }
    run->host_call = (ludo_node_id)cells[2];
    run->host->stroke_sprite(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

static ludo_text_desc host_text(const support_text_desc *of) {
    return (ludo_text_desc){.text = of->text.items,
                            .text_len = (size_t)of->text.count,
                            .font = of->font,
                            .font_size = of->font_size,
                            .position = of->position,
                            .anchor = of->anchor,
                            .paint = host_paint(of->paint),
                            .blend = (ludo_blend)of->blend};
}

bool ludo_support_fill_text(ludo_compiled *run, uint64_t *cells) {
    const ludo_text_desc desc = host_text(ludo_cell_address(cells[1]));
    run->host_call = (ludo_node_id)cells[2];
    run->host->fill_text(run->host->context, (ludo_target_id)cells[0], &desc);
    run->host_call = 0;
    return true;
}

bool ludo_support_measure_text(ludo_compiled *run, uint64_t *cells) {
    const ludo_text_desc desc = host_text(ludo_cell_address(cells[0]));
    const ludo_text_metrics found = run->host->measure_text(run->host->context, &desc);
    *(support_text_metrics *)ludo_cell_address(cells[1]) =
        (support_text_metrics){.advance = found.advance, .bounds = found.bounds};
    return true;
}

bool ludo_support_set_camera(ludo_compiled *run, uint64_t *cells) {
    ludo_target_view *view = ludo_target_of(&run->targets, (ludo_target_id)cells[0]);
    ludo_camera camera = *(const ludo_camera *)ludo_cell_address(cells[1]);
    if (ludo_camera_is_centred(run->build->list.checked, (ludo_node_id)cells[2])) {
        camera.position = ludo_camera_identity(view->size).position;
    }
    const char *problem = ludo_camera_problem(&camera);
    if (problem != NULL) {
        return is_a_bug(run, cells[2], problem);
    }
    view->camera = camera;
    run->host->set_camera(run->host->context, view->target, &camera);
    return true;
}

bool ludo_support_to_world(ludo_compiled *run, uint64_t *cells) {
    const ludo_target_view *view = ludo_target_of(&run->targets, (ludo_target_id)cells[0]);
    const ludo_vec2 *point = ludo_cell_address(cells[1]);
    *(ludo_vec2 *)ludo_cell_address(cells[2]) =
        ludo_camera_to_world(&view->camera, view->size, *point);
    return true;
}

bool ludo_support_to_logical(ludo_compiled *run, uint64_t *cells) {
    const ludo_target_view *view = ludo_target_of(&run->targets, (ludo_target_id)cells[0]);
    const ludo_vec2 *point = ludo_cell_address(cells[1]);
    *(ludo_vec2 *)ludo_cell_address(cells[2]) =
        ludo_camera_to_logical(&view->camera, view->size, *point);
    return true;
}

bool ludo_support_image_size(ludo_compiled *run, uint64_t *cells) {
    *(ludo_vec2 *)ludo_cell_address(cells[1]) =
        run->host->image_size(run->host->context, (ludo_image_id)cells[0]);
    return true;
}

bool ludo_support_image_version(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->host->image_version(run->host->context, (ludo_image_id)cells[0]);
    return true;
}

/* What a frame is lent goes at the turn's end. Top level's bindings live as long as the build. */
static ludo_arena *lending(ludo_compiled *run) {
    return run->input != NULL ? &run->heap.turn : &run->build->arena;
}

bool ludo_support_read_pixels(ludo_compiled *run, uint64_t *cells) {
    ludo_pixels found;
    const char *problem = NULL;
    if (!ludo_pixels_read(run->host, lending(run), (ludo_image_id)cells[0], &found, &problem)) {
        if (problem != NULL) {
            return is_a_bug(run, cells[2], problem);
        }
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
        return false;
    }
    *(support_view *)ludo_cell_address(cells[1]) =
        (support_view){.items = found.items, .count = found.count};
    return true;
}

bool ludo_support_slice_image(ludo_compiled *run, uint64_t *cells) {
    const ludo_host *host = run->host;
    const ludo_rect *region = ludo_cell_address(cells[1]);
    const ludo_image_id of = (ludo_image_id)cells[0];
    const ludo_vec2 image = host->image_size(host->context, of);
    if (!ludo_slice_fits(image, region)) {
        return is_a_bug(run, cells[2], ludo_slice_problem(&run->build->arena, image, region));
    }
    cells[0] = host->slice_image(host->context, of, region);
    if (cells[0] == LUDO_HANDLE_NONE) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
    }
    return cells[0] != LUDO_HANDLE_NONE;
}

static bool make_image(ludo_compiled *run, uint64_t *cells, ludo_made_kind kind) {
    const ludo_vec2 size = *(const ludo_vec2 *)ludo_cell_address(cells[0]);
    const char *problem = NULL;
    const ludo_image_id made = ludo_made_image(run->host, run->constants, &run->build->arena, kind,
                                               run->input != NULL, size, &problem);
    if (problem != NULL) {
        return is_a_bug(run, cells[1], problem);
    }
    if (made == LUDO_HANDLE_NONE) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
    }
    cells[0] = made;
    return made != LUDO_HANDLE_NONE;
}

bool ludo_support_create_target_image(ludo_compiled *run, uint64_t *cells) {
    return make_image(run, cells, LUDO_MADE_TARGET_IMAGE);
}

bool ludo_support_create_pixel_image(ludo_compiled *run, uint64_t *cells) {
    return make_image(run, cells, LUDO_MADE_PIXEL_IMAGE);
}

/* The program writes the host's own memory. */
bool ludo_support_get_pixels(ludo_compiled *run, uint64_t *cells) {
    const ludo_host *host = run->host;
    const ludo_image_id image = (ludo_image_id)cells[0];
    uint32_t *pixels = host->get_pixels(host->context, image);
    if (pixels == NULL) {
        return is_a_bug(run, cells[2], ludo_pixels_none_to_write);
    }
    const ludo_vec2 size = host->image_size(host->context, image);
    *(support_view *)ludo_cell_address(cells[1]) =
        (support_view){.items = pixels, .count = (size_t)size.x * (size_t)size.y};
    return true;
}

bool ludo_support_resize_image(ludo_compiled *run, uint64_t *cells) {
    const ludo_vec2 size = *(const ludo_vec2 *)ludo_cell_address(cells[1]);
    const char *problem = NULL;
    if (ludo_pixels_resize(run->host, run->constants, &run->build->arena, (ludo_image_id)cells[0],
                           size, &problem)) {
        return true;
    }
    if (problem != NULL) {
        return is_a_bug(run, cells[2], problem);
    }
    run->status = LUDO_INTERP_OUT_OF_MEMORY;
    return false;
}

bool ludo_support_decode_image(ludo_compiled *run, uint64_t *cells) {
    const support_view *bytes = ludo_cell_address(cells[1]);
    const ludo_decode_status status = run->host->decode_image(
        run->host->context, (ludo_image_id)cells[0], bytes->items, (size_t)bytes->count);
    if (status == LUDO_DECODE_NO_PIXEL_IMAGE) {
        return is_a_bug(run, cells[3], ludo_pixels_none_to_decode_into);
    }
    support_done *out = ludo_cell_address(cells[2]);
    *out = (support_done){.failed = status != LUDO_DECODE_OK};
    if (out->failed) {
        out->error = (uint8_t)ludo_decode_error_of(status);
    }
    return true;
}

bool ludo_support_draw_into(ludo_compiled *run, uint64_t *cells) {
    const ludo_host *host = run->host;
    const ludo_image_id image = (ludo_image_id)cells[0];
    if (run->input == NULL) {
        ludo_run_refuse(run, (ludo_node_id)cells[1], "a target before the first frame");
        return false;
    }
    const ludo_target_id target = host->draw_into(host->context, image);
    if (target == LUDO_HANDLE_NONE) {
        return is_a_bug(run, cells[1], ludo_target_none_behind);
    }
    if (!ludo_targets_add(&run->targets, &run->arena, target,
                          host->image_size(host->context, image))) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
        return false;
    }
    cells[0] = target;
    return true;
}

/* ---- Sound (ch6 5) ---------------------------------------------------------------------- */

/* What is not there has no value to read. */
static ludo_filter_type host_filter(support_maybe_filter of) {
    return of.is_there ? (ludo_filter_type)of.value : LUDO_FILTER_LOWPASS;
}

static float host_number(support_maybe_f32 of) { return of.is_there ? of.value : 0.0f; }

bool ludo_support_play(ludo_compiled *run, uint64_t *cells) {
    const support_voice_desc *of = ludo_cell_address(cells[0]);
    const ludo_voice_desc desc = {
        .waveform = (ludo_waveform)of->waveform,
        .frequency = of->frequency,
        .amplitude = of->amplitude,
        .pan = of->pan,
        .amplitude_envelope = {of->attack, of->decay, of->sustain, of->release},
        .pitch_envelope = {of->pitch_offset, of->pitch_time},
        .looping = of->looping,
        .has_filter = of->filter.is_there,
        .filter = host_filter(of->filter),
        .cutoff = of->cutoff,
        .resonance = of->resonance,
        .delay = of->delay,
        .has_hold = of->hold.is_there,
        .hold = host_number(of->hold)};
    const char *problem = ludo_voice_problem(&desc, run->constants->sample_rate);
    if (problem != NULL) {
        return is_a_bug(run, cells[1], problem);
    }
    cells[0] = run->host->play(run->host->context, &desc);
    return true;
}

bool ludo_support_set_voice(ludo_compiled *run, uint64_t *cells) {
    const support_voice_patch *of = ludo_cell_address(cells[1]);
    const ludo_voice_patch patch = {.has_frequency = of->frequency.is_there,
                                    .frequency = host_number(of->frequency),
                                    .has_amplitude = of->amplitude.is_there,
                                    .amplitude = host_number(of->amplitude),
                                    .has_pan = of->pan.is_there,
                                    .pan = host_number(of->pan),
                                    .has_filter = of->filter.is_there,
                                    .filter = host_filter(of->filter),
                                    .has_cutoff = of->cutoff.is_there,
                                    .cutoff = host_number(of->cutoff),
                                    .has_resonance = of->resonance.is_there,
                                    .resonance = host_number(of->resonance)};
    const char *problem = ludo_patch_problem(&patch, run->constants->sample_rate);
    if (problem != NULL) {
        return is_a_bug(run, cells[2], problem);
    }
    run->host->set_voice(run->host->context, (ludo_voice_id)cells[0], &patch);
    return true;
}

bool ludo_support_stop(ludo_compiled *run, uint64_t *cells) {
    run->host->stop(run->host->context, (ludo_voice_id)cells[0]);
    return true;
}

bool ludo_support_stop_all(ludo_compiled *run, uint64_t *cells) {
    (void)cells;
    run->host->stop_all(run->host->context);
    return true;
}

bool ludo_support_get_voice(ludo_compiled *run, uint64_t *cells) {
    const uint32_t voice = (uint32_t)cells[0];
    support_maybe_voice *out = ludo_cell_address(cells[1]);
    *out = (support_maybe_voice){.is_there = run->host->voice_is_live(run->host->context, voice),
                                 .value = voice};
    return true;
}

bool ludo_support_cursor(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->host->audio_cursor(run->host->context);
    return true;
}

bool ludo_support_sample_rate(ludo_compiled *run, uint64_t *cells) {
    cells[0] = (uint64_t)(int64_t)run->constants->sample_rate;
    return true;
}

/* ch6 5.2.7. */
bool ludo_support_seconds(ludo_compiled *run, uint64_t *cells) {
    (void)run;
    cells[0] = ludo_f64_cell((double)cells[0] / (double)(int64_t)cells[1]);
    return true;
}

/* ---- The latch (ch6 6.8.1) -------------------------------------------------------------- */

/* The checker refuses a read before the first frame (ch6 6.8.2.1), but for what it leaves to the
   engines (check_early.c). */
static bool has_latch(ludo_compiled *run, uint64_t node) {
    if (run->input == NULL) {
        ludo_run_refuse(run, (ludo_node_id)node,
                        "a read of the input or the render scale before the first frame");
    }
    return run->input != NULL;
}

/* An i32, sign and all. */
static int player_of(uint64_t cell) { return (int)(int64_t)cell; }

bool ludo_support_direction(ludo_compiled *run, uint64_t *cells) {
    const int player = player_of(cells[1]);
    if (!has_latch(run, cells[3])) {
        return false;
    }
    *(ludo_vec2 *)ludo_cell_address(cells[2]) = cells[0] == 1
                                                    ? ludo_input_direction_right(run->input, player)
                                                    : ludo_input_direction_left(run->input, player);
    return true;
}

typedef bool read_button(const ludo_frame_input *input, ludo_button button, int player);

static bool button(ludo_compiled *run, uint64_t *cells, read_button *reads) {
    if (!has_latch(run, cells[2])) {
        return false;
    }
    cells[0] = reads(run->input, (ludo_button)cells[0], player_of(cells[1]));
    return true;
}

bool ludo_support_button_down(ludo_compiled *run, uint64_t *cells) {
    return button(run, cells, ludo_input_button_down);
}

bool ludo_support_button_pressed(ludo_compiled *run, uint64_t *cells) {
    return button(run, cells, ludo_input_button_pressed);
}

bool ludo_support_button_released(ludo_compiled *run, uint64_t *cells) {
    return button(run, cells, ludo_input_button_released);
}

bool ludo_support_connected(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    cells[0] = ludo_input_connected(run->input, player_of(cells[0]));
    return true;
}

bool ludo_support_gamepad_present(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    cells[0] = ludo_input_gamepad_present(run->input, player_of(cells[0]));
    return true;
}

typedef bool read_key(const ludo_frame_input *input, ludo_key key);

static bool key(ludo_compiled *run, uint64_t *cells, read_key *reads) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    cells[0] = reads(run->input, (ludo_key)cells[0]);
    return true;
}

bool ludo_support_key_down(ludo_compiled *run, uint64_t *cells) {
    return key(run, cells, ludo_input_key_down);
}

bool ludo_support_key_pressed(ludo_compiled *run, uint64_t *cells) {
    return key(run, cells, ludo_input_key_pressed);
}

bool ludo_support_key_released(ludo_compiled *run, uint64_t *cells) {
    return key(run, cells, ludo_input_key_released);
}

/* The host's own bytes: they outlive the frame, and the checker lets no view of them do so. */
bool ludo_support_text(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    size_t count = 0;
    const uint8_t *bytes = ludo_input_text(run->input, &count);
    *(support_view *)ludo_cell_address(cells[0]) = (support_view){.items = bytes, .count = count};
    return true;
}

bool ludo_support_last_source(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[0])) {
        return false;
    }
    cells[0] = (uint64_t)run->input->source;
    return true;
}

bool ludo_support_any_pressed(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[0])) {
        return false;
    }
    cells[0] = ludo_input_any_pressed(run->input);
    return true;
}

bool ludo_support_pointer_position(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    *(ludo_vec2 *)ludo_cell_address(cells[0]) = run->input->pointer.position;
    return true;
}

bool ludo_support_scroll(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    *(ludo_vec2 *)ludo_cell_address(cells[0]) = run->input->pointer.scroll;
    return true;
}

bool ludo_support_pointer_over(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[0])) {
        return false;
    }
    cells[0] = run->input->pointer.over;
    return true;
}

bool ludo_support_pointer_motion(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    *(ludo_vec2 *)ludo_cell_address(cells[0]) = run->input->pointer.motion;
    return true;
}

bool ludo_support_pointer_locked(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[0])) {
        return false;
    }
    cells[0] = run->input->pointer.locked;
    return true;
}

bool ludo_support_cursor_visible(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[0])) {
        return false;
    }
    cells[0] = !run->input->pointer.cursor_hidden;
    return true;
}

bool ludo_support_set_cursor_visible(ludo_compiled *run, uint64_t *cells) {
    run->host->set_cursor_visible(run->host->context, (cells[0] & 1u) != 0);
    return true;
}

bool ludo_support_request_pointer_lock(ludo_compiled *run, uint64_t *cells) {
    (void)cells;
    run->host->request_pointer_lock(run->host->context);
    return true;
}

bool ludo_support_release_pointer_lock(ludo_compiled *run, uint64_t *cells) {
    (void)cells;
    run->host->release_pointer_lock(run->host->context);
    return true;
}

bool ludo_support_set_keyboard_player(ludo_compiled *run, uint64_t *cells) {
    int player = LUDO_NO_PLAYER;
    if ((cells[0] & 1u) != 0) {
        player = player_of(cells[1]);
        const char *problem = ludo_keyboard_player_problem(player);
        if (problem != NULL) {
            return is_a_bug(run, cells[2], problem);
        }
    }
    run->host->set_keyboard_player(run->host->context, player);
    return true;
}

typedef bool read_pointer(const ludo_frame_input *input, ludo_pointer_button button);

static bool pointer(ludo_compiled *run, uint64_t *cells, read_pointer *reads) {
    if (!has_latch(run, cells[1])) {
        return false;
    }
    cells[0] = reads(run->input, (ludo_pointer_button)cells[0]);
    return true;
}

bool ludo_support_pointer_down(ludo_compiled *run, uint64_t *cells) {
    return pointer(run, cells, ludo_input_pointer_down);
}

bool ludo_support_pointer_pressed(ludo_compiled *run, uint64_t *cells) {
    return pointer(run, cells, ludo_input_pointer_pressed);
}

bool ludo_support_pointer_released(ludo_compiled *run, uint64_t *cells) {
    return pointer(run, cells, ludo_input_pointer_released);
}

bool ludo_support_render_scale(ludo_compiled *run, uint64_t *cells) {
    if (!has_latch(run, cells[0])) {
        return false;
    }
    cells[0] = ludo_f32_cell(run->input->render_scale);
    return true;
}

bool ludo_support_set_render_scale(ludo_compiled *run, uint64_t *cells) {
    run->host->set_render_scale(run->host->context, ludo_cell_f32(cells[0]));
    return true;
}

/* ---- Storage (ch6 8) -------------------------------------------------------------------- */

/* ch6 8.10: too large is the one failure there is, and the first variant. */
bool ludo_support_storage_write(ludo_compiled *run, uint64_t *cells) {
    const support_view *bytes = ludo_cell_address(cells[1]);
    const ludo_host_status status = run->host->storage_write(
        run->host->context, (ludo_storage_id)cells[0], bytes->items, (size_t)bytes->count);
    *(support_done *)ludo_cell_address(cells[2]) = (support_done){.failed = status != LUDO_HOST_OK};
    return true;
}

/* The bytes are the host's only until it is called again, and nothing it does later may show in
   them (ch6 8.6.1, 8.24). A frame's copy goes at the turn's end. Top level's bindings live as long
   as the build. False when there is no memory. */
static bool copied(ludo_compiled *run, const uint8_t *bytes, size_t count, support_view *out) {
    uint8_t *copy = ludo_arena_alloc(lending(run), count + 1);
    if (copy == NULL) {
        return false;
    }
    if (count != 0) {
        memcpy(copy, bytes, count);
    }
    *out = (support_view){.items = copy, .count = count};
    return true;
}

/* The same for a call with no error to give, where no memory ends the run. */
static bool copy_bytes(ludo_compiled *run, const uint8_t *bytes, size_t count, support_view *out) {
    const bool is_kept = copied(run, bytes, count, out);
    if (!is_kept) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
    }
    return is_kept;
}

bool ludo_support_storage_read(ludo_compiled *run, uint64_t *cells) {
    support_maybe_view *out = ludo_cell_address(cells[1]);
    const uint8_t *bytes = NULL;
    size_t count = 0;
    *out = (support_maybe_view){.is_there = run->host->storage_read(
                                    run->host->context, (ludo_storage_id)cells[0], &bytes, &count)};
    return !out->is_there || copy_bytes(run, bytes, count, &out->value);
}

static support_file_number file_number(ludo_file_status status, uint64_t value) {
    support_file_number out = {.failed = status != LUDO_FILE_OK, .is.value = value};
    if (out.failed) {
        out.is.error = (uint8_t)ludo_file_error_of(status);
    }
    return out;
}

static support_done file_done(ludo_file_status status) {
    support_done out = {.failed = status != LUDO_FILE_OK};
    if (out.failed) {
        out.error = (uint8_t)ludo_file_error_of(status);
    }
    return out;
}

bool ludo_support_list_files(ludo_compiled *run, uint64_t *cells) {
    support_file_number *out = ludo_cell_address(cells[1]);
    size_t count = 0;
    const ludo_file_status status =
        run->host->list_files(run->host->context, (ludo_folder_id)cells[0], &count);
    *out = file_number(status, count);
    return true;
}

bool ludo_support_listed_file(ludo_compiled *run, uint64_t *cells) {
    const uint8_t *path = NULL;
    size_t length = 0;
    const size_t count = run->host->listed_file(run->host->context, (ludo_folder_id)cells[0],
                                                (size_t)cells[1], &path, &length);
    if (path == NULL) {
        const fault_state outside = {
            .kind = LUDO_FAULT_OUT_OF_BOUNDS,
            .node = (ludo_node_id)cells[3],
            .values = {{"index", cells[1], false}, {"length", count, false}},
            .value_count = 2};
        ludo_run_fault(run, &outside);
        return false;
    }
    return copy_bytes(run, path, length, ludo_cell_address(cells[2]));
}

bool ludo_support_read_file(ludo_compiled *run, uint64_t *cells) {
    const support_view *path = ludo_cell_address(cells[1]);
    support_file_bytes *out = ludo_cell_address(cells[2]);
    const uint8_t *bytes = NULL;
    size_t length = 0;
    ludo_file_status status =
        run->host->read_file(run->host->context, (ludo_folder_id)cells[0], path->items,
                             (size_t)path->count, &bytes, &length);
    support_view kept = {0};
    if (status == LUDO_FILE_OK && !copied(run, bytes, length, &kept)) {
        status = LUDO_FILE_NO_MEMORY;
    }
    *out = (support_file_bytes){.failed = status != LUDO_FILE_OK, .is.value = kept};
    if (out->failed) {
        out->is.error = (uint8_t)ludo_file_error_of(status);
    }
    return true;
}

bool ludo_support_write_file(ludo_compiled *run, uint64_t *cells) {
    const support_view *path = ludo_cell_address(cells[1]);
    const support_view *bytes = ludo_cell_address(cells[2]);
    const ludo_file_status status =
        run->host->write_file(run->host->context, (ludo_folder_id)cells[0], path->items,
                              (size_t)path->count, bytes->items, (size_t)bytes->count);
    *(support_done *)ludo_cell_address(cells[3]) = file_done(status);
    return true;
}

bool ludo_support_file_version(ludo_compiled *run, uint64_t *cells) {
    const support_view *path = ludo_cell_address(cells[1]);
    uint64_t version = 0;
    const ludo_file_status status = run->host->file_version(
        run->host->context, (ludo_folder_id)cells[0], path->items, (size_t)path->count, &version);
    *(support_file_number *)ludo_cell_address(cells[2]) = file_number(status, version);
    return true;
}

bool ludo_support_delete_file(ludo_compiled *run, uint64_t *cells) {
    const support_view *path = ludo_cell_address(cells[1]);
    const ludo_file_status status = run->host->delete_file(
        run->host->context, (ludo_folder_id)cells[0], path->items, (size_t)path->count);
    *(support_done *)ludo_cell_address(cells[2]) = file_done(status);
    return true;
}

bool ludo_support_rename_file(ludo_compiled *run, uint64_t *cells) {
    const support_view *path = ludo_cell_address(cells[1]);
    const support_view *to = ludo_cell_address(cells[2]);
    const ludo_file_status status =
        run->host->rename_file(run->host->context, (ludo_folder_id)cells[0], path->items,
                               (size_t)path->count, to->items, (size_t)to->count);
    *(support_done *)ludo_cell_address(cells[3]) = file_done(status);
    return true;
}
