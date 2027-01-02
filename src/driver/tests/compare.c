#include "compare.h"

#include "interp/target.h"

#include "../bindings.h"
#include "../report.h"
#include "../turn.h"

#include <stdio.h>
#include <string.h>

/* What a run did, as text: a line for each thing, its fields set apart by tabs, and the
   first of them saying when and what. Nothing in a field is a tab or a line end. */
typedef struct recorder {
    ludo_stub_state state;
    ludo_host stub; /* which answers every call */
    ludo_arena arena;
    ludo_stub_folder folder;
    char *text;
    size_t length;
    size_t capacity;
    uint64_t frame; /* 0 before the first */
    bool out_of_memory;
    ludo_interp_status status;
    const char *fault; /* the kind of the one that ended it, or NULL */
    size_t printed;    /* the last line it printed: where in the text, and how long; 0 for none */
    size_t printed_length;
    bool on_canvas; /* play.on_canvas */
    ludo_vec2 canvas;
    ludo_targets targets;    /* of this frame, so far */
    ludo_target_id drawn_on; /* the last one; what is measured is measured for it */
    ludo_image_id taken[8];  /* the pixel images it drew, whose pixels a host took then */
    size_t taken_count;
    bool turned; /* one of them was, which on_canvas does not know */
} recorder;

/* ---- Writing it down --------------------------------------------------------------- */

static void put(recorder *out, char byte) {
    char *text =
        ludo_arena_grow(&out->arena, out->text, out->length, &out->capacity, sizeof *out->text);
    if (text == NULL) {
        out->out_of_memory = true;
        return;
    }
    out->text = text;
    out->text[out->length++] = byte;
}

static void put_text(recorder *out, const char *text) {
    while (*text != '\0') {
        put(out, *text++);
    }
}

static void begin(recorder *out, const char *what) {
    char when[48] = "before the first frame, ";
    if (out->frame != 0) {
        (void)snprintf(when, sizeof when, "frame %llu, ", (unsigned long long)out->frame);
    }
    put_text(out, when);
    put_text(out, what);
}

static void end(recorder *out) { put(out, '\n'); }

static void key(recorder *out, const char *name) {
    put(out, '\t');
    put_text(out, name);
    put(out, '=');
}

static void add_integer(recorder *out, const char *name, uint64_t value) {
    char digits[24];
    (void)snprintf(digits, sizeof digits, "%llu", (unsigned long long)value);
    key(out, name);
    put_text(out, digits);
}

/* The bits are what is compared: they tell 0 from -0, and one NaN from another. */
static void add_float(recorder *out, const char *name, float value) {
    char digits[48];
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof bits);
    (void)snprintf(digits, sizeof digits, "%.9g (0x%08lx)", (double)value, (unsigned long)bits);
    key(out, name);
    put_text(out, digits);
}

static void add_vec2(recorder *out, const char *x, const char *y, ludo_vec2 value) {
    add_float(out, x, value.x);
    add_float(out, y, value.y);
}

/* As if the program had multiplied, to the bit: by the zoom before what moves it, and each product
   rounded, which one expression would let a compiler leave out. */
static float placed(float world, float zoom, float position, float target) {
    const float centre = position * zoom;
    const float from_corner = world * zoom;
    const float moved = target / 2.0f - centre;
    return from_corner + moved;
}

static void add_target(recorder *out, ludo_target_id target) {
    add_integer(out, "target", target);
    out->drawn_on = target;
}

/* A picture is taken to be drawn over the whole canvas. */
static float enlarged(const recorder *out, const ludo_target_view *view) {
    return out->canvas.x / view->size.x;
}

static void add_place(recorder *out, const char *x, const char *y, ludo_vec2 value) {
    if (out->on_canvas) {
        const ludo_target_view *view = ludo_target_of(&out->targets, out->drawn_on);
        const ludo_camera *by = &view->camera;
        const float scale = enlarged(out, view);
        value.x = placed(value.x, by->zoom, by->position.x, view->size.x) * scale;
        value.y = placed(value.y, by->zoom, by->position.y, view->size.y) * scale;
    }
    add_vec2(out, x, y, value);
}

static float scaled(recorder *out, float length) {
    if (!out->on_canvas) {
        return length;
    }
    const ludo_target_view *view = ludo_target_of(&out->targets, out->drawn_on);
    return length * view->camera.zoom * enlarged(out, view);
}

static void add_size(recorder *out, ludo_vec2 value) {
    add_vec2(out, "size.x", "size.y", (ludo_vec2){scaled(out, value.x), scaled(out, value.y)});
}

static void add_bytes(recorder *out, const char *name, const uint8_t *bytes, size_t length) {
    static const char hex[] = "0123456789abcdef";
    key(out, name);
    put(out, '\'');
    for (size_t i = 0; i < length; i++) {
        if (bytes[i] >= 0x20 && bytes[i] < 0x7F && bytes[i] != '\\') {
            put(out, (char)bytes[i]);
        } else {
            put_text(out, "\\x");
            put(out, hex[bytes[i] >> 4]);
            put(out, hex[bytes[i] & 15]);
        }
    }
    put(out, '\'');
}

/* Only what the kind makes live: the rest is nobody's to read. */
static void add_paint(recorder *out, const ludo_paint *paint, ludo_blend blend) {
    if (paint->kind == LUDO_PAINT_TEXTURE) {
        add_integer(out, "paint.image", paint->texture.image);
        add_integer(out, "paint.mapping", paint->texture.mapping);
        add_vec2(out, "paint.offset.x", "paint.offset.y", paint->texture.offset);
    } else {
        add_integer(out, "paint.r", paint->color.r);
        add_integer(out, "paint.g", paint->color.g);
        add_integer(out, "paint.b", paint->color.b);
        add_integer(out, "paint.a", paint->color.a);
    }
    add_integer(out, "blend", blend);
}

/* ---- The host ------------------------------------------------------------------------ */

static void on_set_camera(void *context, ludo_target_id target, const ludo_camera *camera) {
    recorder *out = context;
    begin(out, "set_camera");
    add_target(out, target);
    add_vec2(out, "position.x", "position.y", camera->position);
    add_float(out, "zoom", camera->zoom);
    add_float(out, "angle", camera->angle);
    end(out);
    ludo_target_of(&out->targets, target)->camera = *camera;
    out->turned = out->turned || camera->angle != 0.0f;
}

static void on_fill_rect(void *context, ludo_target_id target, const ludo_rect_desc *desc) {
    recorder *out = context;
    begin(out, "fill_rect");
    add_target(out, target);
    add_place(out, "position.x", "position.y", desc->position);
    add_size(out, desc->size);
    add_paint(out, &desc->paint, desc->blend);
    end(out);
}

static void on_fill_ellipse(void *context, ludo_target_id target, const ludo_ellipse_desc *desc) {
    recorder *out = context;
    begin(out, "fill_ellipse");
    add_target(out, target);
    add_place(out, "position.x", "position.y", desc->position);
    add_size(out, desc->size);
    add_paint(out, &desc->paint, desc->blend);
    end(out);
}

static void on_stroke_rect(void *context, ludo_target_id target,
                           const ludo_rect_stroke_desc *desc) {
    recorder *out = context;
    begin(out, "stroke_rect");
    add_target(out, target);
    add_place(out, "position.x", "position.y", desc->position);
    add_size(out, desc->size);
    add_float(out, "thickness", scaled(out, desc->thickness));
    add_paint(out, &desc->paint, desc->blend);
    end(out);
}

static void on_stroke_line(void *context, ludo_target_id target, const ludo_line_desc *desc) {
    recorder *out = context;
    begin(out, "stroke_line");
    add_target(out, target);
    add_place(out, "point_a.x", "point_a.y", desc->point_a);
    add_place(out, "point_b.x", "point_b.y", desc->point_b);
    add_float(out, "thickness", scaled(out, desc->thickness));
    add_paint(out, &desc->paint, desc->blend);
    end(out);
}

static void on_stroke_ellipse(void *context, ludo_target_id target,
                              const ludo_ellipse_stroke_desc *desc) {
    recorder *out = context;
    begin(out, "stroke_ellipse");
    add_target(out, target);
    add_place(out, "position.x", "position.y", desc->position);
    add_size(out, desc->size);
    add_float(out, "thickness", scaled(out, desc->thickness));
    add_paint(out, &desc->paint, desc->blend);
    end(out);
}

static void on_fill_triangle(void *context, ludo_target_id target, const ludo_triangle_desc *desc) {
    recorder *out = context;
    begin(out, "fill_triangle");
    add_target(out, target);
    add_place(out, "point_a.x", "point_a.y", desc->point_a);
    add_place(out, "point_b.x", "point_b.y", desc->point_b);
    add_place(out, "point_c.x", "point_c.y", desc->point_c);
    add_paint(out, &desc->paint, desc->blend);
    end(out);
}

static void on_stroke_triangle(void *context, ludo_target_id target,
                               const ludo_triangle_stroke_desc *desc) {
    recorder *out = context;
    begin(out, "stroke_triangle");
    add_target(out, target);
    add_place(out, "point_a.x", "point_a.y", desc->point_a);
    add_place(out, "point_b.x", "point_b.y", desc->point_b);
    add_place(out, "point_c.x", "point_c.y", desc->point_c);
    add_float(out, "thickness", scaled(out, desc->thickness));
    add_paint(out, &desc->paint, desc->blend);
    end(out);
}

static void add_text_desc(recorder *out, const ludo_text_desc *desc) {
    add_bytes(out, "text", desc->text, desc->text_len);
    add_integer(out, "font", desc->font);
    add_float(out, "font_size", scaled(out, desc->font_size));
    add_place(out, "position.x", "position.y", desc->position);
    add_vec2(out, "anchor.x", "anchor.y", desc->anchor);
    add_paint(out, &desc->paint, desc->blend);
}

static void on_fill_text(void *context, ludo_target_id target, const ludo_text_desc *desc) {
    recorder *out = context;
    begin(out, "fill_text");
    add_target(out, target);
    add_text_desc(out, desc);
    end(out);
}

static ludo_text_metrics on_measure_text(void *context, const ludo_text_desc *desc) {
    recorder *out = context;
    begin(out, "measure_text");
    add_text_desc(out, desc);
    end(out);
    return out->stub.measure_text(out->stub.context, desc);
}

static ludo_vec2 on_image_size(void *context, ludo_image_id image) {
    recorder *out = context;
    begin(out, "image_size");
    add_integer(out, "image", image);
    end(out);
    return out->stub.image_size(out->stub.context, image);
}

static ludo_image_id on_slice_image(void *context, ludo_image_id image, const ludo_rect *region) {
    recorder *out = context;
    begin(out, "slice_image");
    add_integer(out, "image", image);
    add_vec2(out, "position.x", "position.y", region->position);
    add_vec2(out, "size.x", "size.y", region->size);
    end(out);
    return out->stub.slice_image(out->stub.context, image, region);
}

static bool on_read_pixels(void *context, ludo_image_id image, uint32_t *pixels) {
    recorder *out = context;
    begin(out, "read_pixels");
    add_integer(out, "image", image);
    end(out);
    return out->stub.read_pixels(out->stub.context, image, pixels);
}

static uint32_t on_image_version(void *context, ludo_image_id image) {
    recorder *out = context;
    begin(out, "image_version");
    add_integer(out, "image", image);
    end(out);
    return out->stub.image_version(out->stub.context, image);
}

static ludo_image_id on_create_pixel_image(void *context, int32_t width, int32_t height) {
    recorder *out = context;
    begin(out, "create_pixel_image");
    add_integer(out, "width", (uint64_t)width);
    add_integer(out, "height", (uint64_t)height);
    end(out);
    return out->stub.create_pixel_image(out->stub.context, width, height);
}

static uint32_t *on_get_pixels(void *context, ludo_image_id image) {
    recorder *out = context;
    begin(out, "get_pixels");
    add_integer(out, "image", image);
    end(out);
    return out->stub.get_pixels(out->stub.context, image);
}

static ludo_resized on_resize_image(void *context, ludo_image_id image, int32_t width,
                                    int32_t height) {
    recorder *out = context;
    begin(out, "resize_image");
    add_integer(out, "image", image);
    add_integer(out, "width", (uint64_t)width);
    add_integer(out, "height", (uint64_t)height);
    end(out);
    return out->stub.resize_image(out->stub.context, image, width, height);
}

static ludo_decode_status on_decode_image(void *context, ludo_image_id image, const uint8_t *bytes,
                                          size_t len) {
    recorder *out = context;
    begin(out, "decode_image");
    add_integer(out, "image", image);
    add_bytes(out, "bytes", bytes, len);
    end(out);
    return out->stub.decode_image(out->stub.context, image, bytes, len);
}

static ludo_image_id on_image_behind(void *context, ludo_image_id image) {
    recorder *out = context; /* only the interpreter asks */
    return out->stub.image_behind(out->stub.context, image);
}

/* What a pixel image has now, as one number. Nothing for any other. */
static void add_pixels_of(recorder *out, ludo_image_id image) {
    const uint32_t *pixels = out->stub.get_pixels(out->stub.context, image);
    if (pixels == NULL) {
        return;
    }
    const ludo_vec2 size = out->stub.image_size(out->stub.context, image);
    uint64_t hash = 14695981039346656037u;
    for (size_t i = 0; i < (size_t)size.x * (size_t)size.y; i++) {
        hash = (hash ^ pixels[i]) * 1099511628211u;
    }
    begin(out, "its pixels");
    add_integer(out, "image", image);
    add_integer(out, "hash", hash);
    end(out);
}

/* ch6 4.9.5.1: what a pixel image shows in a frame is settled at its first drawing call. */
static void take_pixels(recorder *out, ludo_image_id drawn) {
    const ludo_image_id image = out->stub.image_behind(out->stub.context, drawn);
    if (out->stub.get_pixels(out->stub.context, image) == NULL) {
        return;
    }
    for (size_t i = 0; i < out->taken_count; i++) {
        if (out->taken[i] == image) {
            return;
        }
    }
    if (out->taken_count == sizeof out->taken / sizeof out->taken[0]) {
        out->out_of_memory = true;
        return;
    }
    out->taken[out->taken_count++] = image;
    add_pixels_of(out, image);
}

/* And at the end of a frame, or of top level. */
static void take_all_pixels(recorder *out) {
    for (size_t i = 0; i < out->state.pixel_images.count; i++) {
        add_pixels_of(out, LUDO_STUB_PIXEL_IMAGE + (ludo_image_id)i);
    }
    out->taken_count = 0;
}

static ludo_image_id on_create_target_image(void *context, int32_t width, int32_t height) {
    recorder *out = context;
    begin(out, "create_target_image");
    add_integer(out, "width", (uint64_t)width);
    add_integer(out, "height", (uint64_t)height);
    end(out);
    return out->stub.create_target_image(out->stub.context, width, height);
}

static ludo_target_id on_draw_into(void *context, ludo_image_id image) {
    recorder *out = context;
    begin(out, "draw_into");
    add_integer(out, "image", image);
    end(out);
    const ludo_target_id made = out->stub.draw_into(out->stub.context, image);
    if (made != LUDO_HANDLE_NONE &&
        !ludo_targets_add(&out->targets, &out->arena, made,
                          out->stub.image_size(out->stub.context, image))) {
        out->out_of_memory = true;
    }
    return made;
}

static bool on_draws_itself(void *context, ludo_target_id target, ludo_image_id image) {
    recorder *out = context;
    return out->stub.draws_itself(out->stub.context, target, image);
}

static void add_sprite_desc(recorder *out, const ludo_sprite_desc *desc) {
    add_integer(out, "image", desc->image);
    add_place(out, "position.x", "position.y", desc->position);
    add_size(out, desc->size);
    add_vec2(out, "anchor.x", "anchor.y", desc->anchor);
    add_vec2(out, "rotation_anchor.x", "rotation_anchor.y", desc->rotation_anchor);
    add_float(out, "angle", desc->angle);
    add_integer(out, "flip_horizontal", desc->flip_horizontal);
    add_integer(out, "flip_vertical", desc->flip_vertical);
    add_paint(out, &desc->paint, desc->blend);
}

static void on_fill_sprite(void *context, ludo_target_id target, const ludo_sprite_desc *desc) {
    recorder *out = context;
    take_pixels(out, desc->image);
    begin(out, "fill_sprite");
    add_target(out, target);
    add_sprite_desc(out, desc);
    end(out);
}

static void on_stroke_sprite(void *context, ludo_target_id target,
                             const ludo_sprite_stroke_desc *desc) {
    recorder *out = context;
    take_pixels(out, desc->sprite.image);
    begin(out, "stroke_sprite");
    add_target(out, target);
    add_float(out, "thickness", scaled(out, desc->thickness));
    add_sprite_desc(out, &desc->sprite);
    end(out);
}

static ludo_voice_id on_play(void *context, const ludo_voice_desc *desc) {
    recorder *out = context;
    begin(out, "play");
    add_integer(out, "waveform", desc->waveform);
    add_float(out, "frequency", desc->frequency);
    add_float(out, "amplitude", desc->amplitude);
    add_float(out, "pan", desc->pan);
    add_float(out, "attack", desc->amplitude_envelope.attack);
    add_float(out, "decay", desc->amplitude_envelope.decay);
    add_float(out, "sustain", desc->amplitude_envelope.sustain);
    add_float(out, "release", desc->amplitude_envelope.release);
    add_float(out, "pitch.start_offset", desc->pitch_envelope.start_offset);
    add_float(out, "pitch.time", desc->pitch_envelope.time);
    add_integer(out, "looping", desc->looping);
    if (desc->has_filter) {
        add_integer(out, "filter", desc->filter);
    }
    add_float(out, "cutoff", desc->cutoff);
    add_float(out, "resonance", desc->resonance);
    add_float(out, "delay", desc->delay);
    if (desc->has_hold) {
        add_float(out, "hold", desc->hold);
    }
    end(out);
    return out->stub.play(out->stub.context, desc);
}

static void on_stop(void *context, ludo_voice_id voice) {
    recorder *out = context;
    begin(out, "stop");
    add_integer(out, "voice", voice);
    end(out);
}

static void on_stop_all(void *context) {
    recorder *out = context;
    begin(out, "stop_all");
    end(out);
}

static bool on_voice_is_live(void *context, ludo_voice_id voice) {
    recorder *out = context;
    begin(out, "voice_is_live");
    add_integer(out, "voice", voice);
    end(out);
    return out->stub.voice_is_live(out->stub.context, voice);
}

static void on_set_voice(void *context, ludo_voice_id voice, const ludo_voice_patch *patch) {
    recorder *out = context;
    begin(out, "set_voice");
    add_integer(out, "voice", voice);
    if (patch->has_frequency) {
        add_float(out, "frequency", patch->frequency);
    }
    if (patch->has_amplitude) {
        add_float(out, "amplitude", patch->amplitude);
    }
    if (patch->has_pan) {
        add_float(out, "pan", patch->pan);
    }
    if (patch->has_filter) {
        add_integer(out, "filter", patch->filter);
    }
    if (patch->has_cutoff) {
        add_float(out, "cutoff", patch->cutoff);
    }
    if (patch->has_resonance) {
        add_float(out, "resonance", patch->resonance);
    }
    end(out);
}

static uint64_t on_audio_cursor(void *context) {
    recorder *out = context;
    begin(out, "audio_cursor");
    end(out);
    return out->stub.audio_cursor(out->stub.context);
}

static void on_set_render_scale(void *context, float scale) {
    recorder *out = context;
    begin(out, "set_render_scale");
    add_float(out, "scale", scale);
    end(out);
    out->stub.set_render_scale(out->stub.context, scale);
}

static void on_set_cursor_visible(void *context, bool visible) {
    recorder *out = context;
    begin(out, "set_cursor_visible");
    add_integer(out, "visible", visible);
    end(out);
    out->stub.set_cursor_visible(out->stub.context, visible);
}

static void on_request_pointer_lock(void *context) {
    recorder *out = context;
    begin(out, "request_pointer_lock");
    end(out);
    out->stub.request_pointer_lock(out->stub.context);
}

static void on_release_pointer_lock(void *context) {
    recorder *out = context;
    begin(out, "release_pointer_lock");
    end(out);
    out->stub.release_pointer_lock(out->stub.context);
}

static void on_set_keyboard_player(void *context, int player) {
    recorder *out = context;
    begin(out, "set_keyboard_player");
    if (player == LUDO_NO_PLAYER) {
        add_integer(out, "nobody", 1);
    } else {
        add_integer(out, "player", (uint64_t)player);
    }
    end(out);
    out->stub.set_keyboard_player(out->stub.context, player);
}

static ludo_host_status on_storage_write(void *context, ludo_storage_id slot, const uint8_t *bytes,
                                         size_t length) {
    recorder *out = context;
    begin(out, "storage_write");
    add_integer(out, "slot", slot);
    add_bytes(out, "bytes", bytes, length);
    end(out);
    return out->stub.storage_write(out->stub.context, slot, bytes, length);
}

static bool on_storage_read(void *context, ludo_storage_id slot, const uint8_t **bytes,
                            size_t *length) {
    recorder *out = context;
    begin(out, "storage_read");
    add_integer(out, "slot", slot);
    end(out);
    return out->stub.storage_read(out->stub.context, slot, bytes, length);
}

static ludo_file_status on_list_files(void *context, ludo_folder_id folder, size_t *count) {
    recorder *out = context;
    begin(out, "list_files");
    add_integer(out, "folder", folder);
    end(out);
    return out->stub.list_files(out->stub.context, folder, count);
}

static size_t on_listed_file(void *context, ludo_folder_id folder, size_t index,
                             const uint8_t **path, size_t *length) {
    recorder *out = context;
    begin(out, "listed_file");
    add_integer(out, "folder", folder);
    add_integer(out, "index", index);
    end(out);
    return out->stub.listed_file(out->stub.context, folder, index, path, length);
}

static ludo_file_status on_read_file(void *context, ludo_folder_id folder, const uint8_t *path,
                                     size_t path_length, const uint8_t **bytes, size_t *length) {
    recorder *out = context;
    begin(out, "read_file");
    add_integer(out, "folder", folder);
    add_bytes(out, "path", path, path_length);
    end(out);
    return out->stub.read_file(out->stub.context, folder, path, path_length, bytes, length);
}

static ludo_file_status on_write_file(void *context, ludo_folder_id folder, const uint8_t *path,
                                      size_t path_length, const uint8_t *bytes, size_t length) {
    recorder *out = context;
    begin(out, "write_file");
    add_integer(out, "folder", folder);
    add_bytes(out, "path", path, path_length);
    add_bytes(out, "bytes", bytes, length);
    end(out);
    return out->stub.write_file(out->stub.context, folder, path, path_length, bytes, length);
}

static ludo_file_status on_file_version(void *context, ludo_folder_id folder, const uint8_t *path,
                                        size_t path_length, uint64_t *version) {
    recorder *out = context;
    begin(out, "file_version");
    add_integer(out, "folder", folder);
    add_bytes(out, "path", path, path_length);
    end(out);
    return out->stub.file_version(out->stub.context, folder, path, path_length, version);
}

static ludo_file_status on_delete_file(void *context, ludo_folder_id folder, const uint8_t *path,
                                       size_t path_length) {
    recorder *out = context;
    begin(out, "delete_file");
    add_integer(out, "folder", folder);
    add_bytes(out, "path", path, path_length);
    end(out);
    return out->stub.delete_file(out->stub.context, folder, path, path_length);
}

static ludo_file_status on_rename_file(void *context, ludo_folder_id folder, const uint8_t *path,
                                       size_t path_length, const uint8_t *to, size_t to_length) {
    recorder *out = context;
    begin(out, "rename_file");
    add_integer(out, "folder", folder);
    add_bytes(out, "path", path, path_length);
    add_bytes(out, "to", to, to_length);
    end(out);
    return out->stub.rename_file(out->stub.context, folder, path, path_length, to, to_length);
}

static void on_print(void *context, const uint8_t *bytes, size_t length) {
    recorder *out = context;
    begin(out, "print");
    out->printed = out->length;
    add_bytes(out, "line", bytes, length);
    out->printed_length = out->length - out->printed;
    end(out);
}

/* ---- A run --------------------------------------------------------------------------- */

/* The report as ludo_diagnostic_json writes it, whole, with a field for each comma. */
/* Two engines have not the same room for calls (ch5 6.1.9), so where one stops, and in the middle
   of what, is its own. What began the calls is not. */
static void record_call_depth(recorder *out, const ludo_fault_report *it) {
    begin(out, "fault");
    add_integer(out, it->kind, it->frame);
    size_t i = 0;
    while (i < it->call_count && it->calls[i].left_out == 0) {
        i++;
    }
    for (i++; i < it->call_count; i++) {
        add_integer(out, it->calls[i].callee, it->calls[i].span.offset);
    }
    end(out);
}

static void record_fault(recorder *out, const subject *program, const ludo_diagnostic *fault) {
    if (strcmp(fault->fault->kind, "call-depth") == 0) {
        record_call_depth(out, fault->fault);
        return;
    }
    const size_t size = ludo_diagnostic_json(program->loaded.session, fault, NULL, 0);
    char *json = ludo_arena_alloc(&out->arena, size);
    if (json == NULL) {
        out->out_of_memory = true;
        return;
    }
    (void)ludo_diagnostic_json(program->loaded.session, fault, json, size);
    begin(out, "fault");
    put(out, '\t');
    bool quoted = false;
    for (size_t i = 0; i < size; i++) {
        if (json[i] == '\\') { /* what it escapes is no quote */
            put(out, json[i++]);
        } else if (json[i] == '"') {
            quoted = !quoted;
        }
        put(out, json[i] == ',' && !quoted ? '\t' : json[i]);
    }
    end(out);
}

static ludo_frame_input input_for(const recorder *out, const play *how, levels *down) {
    ludo_frame_input input = *ludo_stub_frame(&out->state);
    if (how->script == NULL) {
        return input;
    }
    input.keys = (ludo_key_input){0};
    input.pointer = (ludo_pointer_input){0};
    input.source = LUDO_SOURCE_KEYBOARD;
    input.text = NULL;
    memset(input.players, 0, sizeof input.players);
    input.players[0].connected = true;
    input.now_seconds += (double)out->frame / 60.0;
    unsigned gone = 0;
    uint64_t before = out->frame - 1;
    for (size_t i = 0; i < how->script_count; i++) {
        const held *hands = &how->script[i];
        if (before < hands->frames) {
            for (const held *one = hands; one != NULL; one = one->beside) {
                input.players[one->player].down = one->buttons;
                /* Player one has the keyboard too. */
                if (one->player != 0 || hands->source == LUDO_SOURCE_GAMEPAD) {
                    input.players[one->player].pad_down = one->buttons;
                }
                input.players[one->player].direction_left = one->direction;
                input.players[one->player].direction_right = one->right;
            }
            for (size_t k = 0; k < hands->key_count; k++) {
                input.keys.down[hands->keys[k]] = true;
            }
            gone = hands->gone;
            input.pointer = hands->pointer;
            input.source = hands->source;
            input.text = (const uint8_t *)hands->text;
            input.text_length = hands->text != NULL ? strlen(hands->text) : 0;
            break;
        }
        before -= how->script[i].frames;
    }
    for (size_t slot = 0; slot < LUDO_PLAYER_COUNT; slot++) {
        input.players[slot].gamepad = (gone & 1u << slot) == 0;
    }
    /* The lock is the hands', as a browser's is the player's; the cursor is the program's. */
    input.pointer.cursor_hidden = ludo_stub_frame(&out->state)->pointer.cursor_hidden;
    find_edges(down, &input);
    return input;
}

/* As the runner binds one that it cannot load. The bindings are the arena's. */
static void lose_image(const ludo_host_constants *constants, const char *name) {
    for (size_t i = 0; name != NULL && i < constants->image_count; i++) {
        ludo_image_binding *it = (ludo_image_binding *)&constants->images[i];
        if (strcmp(it->name, name) == 0) {
            it->id = LUDO_HANDLE_NONE;
            it->path = "/made/up.png";
            it->problem = "it is not there";
        }
    }
}

/* What happens to the folder before the frame that is next. */
static void change_files(recorder *out, const play *how) {
    for (size_t i = 0; i < how->change_count; i++) {
        const file_change *it = &how->changes[i];
        if (it->frame != out->frame) {
            continue;
        }
        if (it->path == NULL) {
            out->folder.failing = it->failing;
            out->folder.failing_writes = it->failing_writes;
            out->folder.failing_deletes = it->failing_deletes;
            out->folder.failing_renames = it->failing_renames;
        } else if (it->text == NULL) {
            ludo_stub_folder_remove(&out->folder, it->path);
        } else if (!ludo_stub_folder_put(&out->folder, it->path, it->text, strlen(it->text))) {
            out->out_of_memory = true;
        }
    }
}

/* Adds to *out, whose stub is wired. */
static void play_once(recorder *out, side on, const play *how) {
    const ludo_host host = {.context = out,
                            .set_camera = on_set_camera,
                            .fill_rect = on_fill_rect,
                            .fill_ellipse = on_fill_ellipse,
                            .stroke_rect = on_stroke_rect,
                            .stroke_line = on_stroke_line,
                            .stroke_ellipse = on_stroke_ellipse,
                            .fill_triangle = on_fill_triangle,
                            .stroke_triangle = on_stroke_triangle,
                            .stroke_sprite = on_stroke_sprite,
                            .fill_text = on_fill_text,
                            .fill_sprite = on_fill_sprite,
                            .measure_text = on_measure_text,
                            .image_size = on_image_size,
                            .slice_image = on_slice_image,
                            .read_pixels = on_read_pixels,
                            .image_version = on_image_version,
                            .create_pixel_image = on_create_pixel_image,
                            .get_pixels = on_get_pixels,
                            .resize_image = on_resize_image,
                            .decode_image = on_decode_image,
                            .image_behind = on_image_behind,
                            .create_target_image = on_create_target_image,
                            .draw_into = on_draw_into,
                            .draws_itself = on_draws_itself,
                            .play = on_play,
                            .stop = on_stop,
                            .stop_all = on_stop_all,
                            .voice_is_live = on_voice_is_live,
                            .set_voice = on_set_voice,
                            .audio_cursor = on_audio_cursor,
                            .set_render_scale = on_set_render_scale,
                            .set_cursor_visible = on_set_cursor_visible,
                            .request_pointer_lock = on_request_pointer_lock,
                            .release_pointer_lock = on_release_pointer_lock,
                            .set_keyboard_player = on_set_keyboard_player,
                            .storage_write = on_storage_write,
                            .storage_read = on_storage_read,
                            .list_files = on_list_files,
                            .listed_file = on_listed_file,
                            .read_file = on_read_file,
                            .write_file = on_write_file,
                            .file_version = on_file_version,
                            .delete_file = on_delete_file,
                            .rename_file = on_rename_file,
                            .print = on_print};
    ludo_host_constants constants;
    ludo_stub_constants(&constants);
    constants.style = ludo_program_style(on.program->checked);
    constants.failing_allocation = how->failing_allocation;
    out->on_canvas = how->on_canvas;
    out->canvas = constants.canvas_size;
    ludo_targets_begin(&out->targets, &constants);
    if (!bind_stubbed(on.program->checked, &out->arena, &constants)) {
        out->out_of_memory = true;
        return;
    }
    lose_image(&constants, how->missing_image);
    change_files(out, how);
    void *run = NULL;
    levels down = {0};
    out->status = on.engine->open(on.program->checked, &run);
    if (out->status == LUDO_INTERP_OK) {
        out->status = on.engine->start(run, &host, &constants);
    }
    take_all_pixels(out);
    while (out->status == LUDO_INTERP_OK && out->frame < how->frames) {
        out->frame++;
        change_files(out, how);
        ludo_targets_begin(&out->targets, &constants);
        out->drawn_on = constants.screen;
        const ludo_frame_input input = input_for(out, how, &down);
        out->status = on.engine->frame(run, &input);
        take_all_pixels(out);
        ludo_stub_next_frame(&out->state);
    }
    ludo_diagnostic fault;
    if (out->status == LUDO_INTERP_FAULT && on.engine->report(run, &fault)) {
        out->fault = fault.fault->kind;
        record_fault(out, on.program, &fault);
    }
    if (run != NULL && how->executed != NULL && on.engine == &interpreter) {
        const bool *executed = interpreter_executed(run);
        for (size_t i = 0; executed != NULL && i < on.program->checked->ast.count; i++) {
            how->executed[i] = how->executed[i] || executed[i];
        }
    }
    if (run != NULL) {
        on.engine->stop(run);
    }
}

static void record_run(recorder *out, side on, const play *how) {
    *out = (recorder){0};
    ludo_stub_host(&out->state, &out->stub, how->answers);
    out->state.memory = &out->arena;
    out->state.folder = &out->folder;
    if (how->stored_by != NULL) {
        play_once(out, (side){how->stored_by, on.program}, how);
        ludo_stub_slot *slots = out->state.slots;
        ludo_stub_host(&out->state, &out->stub, how->answers);
        out->state.memory = &out->arena;
        out->state.folder = &out->folder;
        out->state.slots = slots;
        out->length = 0;
        out->printed_length = 0;
        out->frame = 0;
        out->fault = NULL;
    }
    play_once(out, on, how);
}

/* ---- The first difference --------------------------------------------------------------- */

/* A piece of a run's text, up to a tab or a line end. */
typedef struct piece {
    const char *text;
    size_t length;
} piece;

static piece cut(const char **at, const char *last, char separator) {
    piece out = {.text = *at};
    while (*at != last && **at != separator) {
        (*at)++;
    }
    out.length = (size_t)(*at - out.text);
    *at += *at != last ? 1 : 0;
    return out;
}

static bool same(piece a, piece b) {
    return a.length == b.length && (a.length == 0 || memcmp(a.text, b.text, a.length) == 0);
}

typedef struct sentence {
    char *text;
    size_t capacity;
    size_t length;
} sentence;

static void say(sentence *out, const char *text, size_t length) {
    for (size_t i = 0; i < length && out->length + 1 < out->capacity; i++) {
        out->text[out->length++] = text[i] == '\t' ? ' ' : text[i];
    }
    out->text[out->length] = '\0';
}

static void say_words(sentence *out, const char *words) { say(out, words, strlen(words)); }

/* What is far from the difference is left out. */
static void say_piece(sentence *out, piece it, size_t difference) {
    enum { START = 24, NEAR = 60 };
    if (it.text == NULL) {
        say_words(out, "nothing more");
        return;
    }
    size_t from = 0;
    if (difference > START + NEAR) {
        from = difference - NEAR;
        say(out, it.text, START);
        say_words(out, "...");
    }
    const bool cut_short = it.length - from > (size_t)2 * NEAR;
    say(out, it.text + from, cut_short ? (size_t)2 * NEAR : it.length - from);
    say_words(out, cut_short ? "..." : "");
}

static void say_both(sentence *out, piece a, piece b) {
    size_t at = 0;
    while (at < a.length && at < b.length && a.text[at] == b.text[at]) {
        at++;
    }
    say_piece(out, a, at);
    say_words(out, " in the first run, ");
    say_piece(out, b, at);
    say_words(out, " in the second");
}

static piece next_line(const char **at, const char *last) {
    return *at != last ? cut(at, last, '\n') : (piece){0};
}

static void explain(sentence *out, piece a, piece b) {
    const char *in_a = a.text;
    const char *in_b = b.text;
    if (a.text == NULL || b.text == NULL) {
        say_both(out, a, b);
        return;
    }
    const char *const last_a = a.text + a.length;
    const char *const last_b = b.text + b.length;
    const piece what = cut(&in_a, last_a, '\t');
    if (!same(what, cut(&in_b, last_b, '\t'))) {
        say_both(out, a, b);
        return;
    }
    piece field_a;
    piece field_b;
    do {
        field_a = in_a != last_a ? cut(&in_a, last_a, '\t') : (piece){0};
        field_b = in_b != last_b ? cut(&in_b, last_b, '\t') : (piece){0};
    } while (same(field_a, field_b) && (in_a != last_a || in_b != last_b));
    say(out, what.text, what.length);
    say_words(out, ": ");
    say_both(out, field_a, field_b);
}

static bool same_text(const recorder *a, const recorder *b, sentence *why) {
    const char *in_a = a->length != 0 ? a->text : "";
    const char *in_b = b->length != 0 ? b->text : "";
    const char *const last_a = in_a + a->length;
    const char *const last_b = in_b + b->length;
    while (in_a != last_a || in_b != last_b) {
        const piece line_a = next_line(&in_a, last_a);
        const piece line_b = next_line(&in_b, last_b);
        if (!same(line_a, line_b)) {
            explain(why, line_a, line_b);
            return false;
        }
    }
    return true;
}

/* Whether a run ended as it was to. */
static bool ended_well(const recorder *it, const play *how, const char *which, sentence *why) {
    char words[160];
    const char *how_it_ended = it->fault != NULL                         ? it->fault
                               : it->status == LUDO_INTERP_OK            ? "no fault"
                               : it->status == LUDO_INTERP_OUT_OF_MEMORY ? "no memory"
                               : it->status == LUDO_INTERP_UNCHECKED     ? "something not built yet"
                                                                         : "an incomplete host";
    const char *wanted = how->fault != NULL ? how->fault : "no fault";
    if (it->status == LUDO_INTERP_FAULT && it->fault == NULL) {
        how_it_ended = "a fault without a report";
    }
    if (strcmp(how_it_ended, wanted) == 0) {
        return true;
    }
    (void)snprintf(words, sizeof words, "the %s run ended in frame %llu with %s, and not with %s",
                   which, (unsigned long long)it->frame, how_it_ended, wanted);
    say_words(why, words);
    if (it->fault != NULL && it->printed_length != 0) {
        say_words(why, "; the last it printed:");
        say(why, it->text + it->printed, it->printed_length);
    }
    return false;
}

static bool contains(const recorder *it, const char *part) {
    const size_t length = strlen(part);
    size_t at = 0;
    while (at + length <= it->length && memcmp(it->text + at, part, length) != 0) {
        at++;
    }
    return at + length <= it->length;
}

/* Of one run: the other's text is the same. */
static bool shows_all(const recorder *it, const play *how, sentence *why) {
    for (size_t i = 0; i < how->show_count; i++) {
        if (!contains(it, how->shows[i])) {
            say_words(why, "neither run shows ");
            say_words(why, how->shows[i]);
            return false;
        }
    }
    return true;
}

bool compare_runs(side first, side second, const play *how, char *why, size_t capacity) {
    recorder a;
    recorder b;
    sentence out = {.text = why, .capacity = capacity};
    record_run(&a, first, how);
    record_run(&b, second, how);
    bool equal = !a.out_of_memory && !b.out_of_memory;
    if (!equal) {
        say_words(&out, "no memory to write a run down");
    } else if (how->on_canvas && (a.turned || b.turned)) {
        say_words(&out, "on_canvas does not know a turned camera");
        equal = false;
    }
    equal = equal && same_text(&a, &b, &out) && ended_well(&a, how, "first", &out) &&
            ended_well(&b, how, "second", &out) && shows_all(&a, how, &out);
    ludo_arena_destroy(&a.arena);
    ludo_arena_destroy(&b.arena);
    ludo_stub_folder_destroy(&a.folder);
    ludo_stub_folder_destroy(&b.folder);
    return equal;
}

bool plays_the_same(const subject *program, const engine *first, const engine *second,
                    const play *how) {
    char why[1024] = "";
    if (compare_runs((side){first, program}, (side){second, program}, how, why, sizeof why)) {
        return true;
    }
    (void)fprintf(stderr, "%s, %s host, first on the %s and then on the %s: %s\n", program->name,
                  how->answers != NULL ? how->answers->name : "quiet", first->name, second->name,
                  why);
    return false;
}

/* ---- What is played ------------------------------------------------------------------- */

static bool checks(subject *it) {
    if (it->checked->diagnostic_count == 0) {
        return true;
    }
    (void)print_diagnostics(it->loaded.session, it->checked->diagnostics,
                            it->checked->diagnostic_count);
    it->checked = NULL;
    return false;
}

bool subject_open(subject *out, const char *path) {
    *out = (subject){.name = path};
    return load_and_check(path, NULL, &out->loaded, &out->checked) == 0 && checks(out);
}

bool subject_from_source(subject *out, const char *name, const char *source) {
    *out = (subject){.name = name};
    return ludo_session_create(&out->loaded.session) == LUDO_FRONTEND_OK &&
           ludo_parse_file(out->loaded.session, name, source, strlen(source), &out->loaded.entry) ==
               LUDO_FRONTEND_OK &&
           ludo_check_program(out->loaded.session, out->loaded.entry, &out->checked) ==
               LUDO_FRONTEND_OK &&
           checks(out);
}

void subject_close(subject *it) { unload_program(&it->loaded); }
