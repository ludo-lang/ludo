/* The support code: C that compiled code calls (ADR-0071). What the interpreter has already is
   shared with it wherever that takes none of the interpreter's own values.

   Every support function has one signature, so a target needs no rule for passing floats or
   structs to C. Each argument is a cell of 64 bits, as a temp holds it, and so is the result,
   which goes to cells[0]. An aggregate is passed as an address. False ends the run: the function
   has said why, in the run's status and fault.

   A new one is a name here, a row in support.c, and its body in the support_*.c of its subject.
   Private to src/compiler/. */
#ifndef LUDO_SUPPORT_H
#define LUDO_SUPPORT_H

#include "ludo_compiler.h"

#include <string.h>

typedef enum support_which {
    SUPPORT_FAULT,   /* the ir_fault's index, then what it takes. Never true */
    SUPPORT_FMOD_32, /* a % b, both f32 */
    SUPPORT_FMOD_64,
    SUPPORT_CAST,        /* the ludo_type_kind it is of, the one it becomes, the value */
    SUPPORT_SCREEN,      /* the target the frame entry draws to */
    SUPPORT_CANVAS_SIZE, /* where to write the vec2 */
    SUPPORT_CANVAS_CENTRE,
    SUPPORT_PRINT, /* the address of a support_view */
    /* A call of the host's takes what the program's call takes (support_host.c): a struct as the
       address of its C twin below, and text as a support_view's. */
    SUPPORT_FILL_RECT,
    SUPPORT_FILL_ELLIPSE,
    SUPPORT_STROKE_RECT,
    SUPPORT_STROKE_LINE,
    SUPPORT_STROKE_ELLIPSE,
    SUPPORT_FILL_TRIANGLE,
    SUPPORT_STROKE_TRIANGLE,
    /* These two may be a bug as well (ch6 4.12.5). */
    SUPPORT_FILL_SPRITE,
    SUPPORT_STROKE_SPRITE,
    SUPPORT_FILL_TEXT,
    SUPPORT_MEASURE_TEXT, /* and where to write a support_text_metrics */
    SUPPORT_TO_WORLD,     /* the target, the address of a vec2, where to write the other */
    SUPPORT_TO_LOGICAL,
    SUPPORT_IMAGE_SIZE, /* the image, where to write the vec2 */
    SUPPORT_IMAGE_VERSION,
    /* The ones that may be a bug
       (ch6 4.2.9.4, 4.9.3.1, 4.9.8.1, 4.9.13.3, 4.9.15, 4.9.16.3, 4.12.2, 4.12.3, 5.7.8) take the
       call's node last. */
    SUPPORT_SET_CAMERA,          /* the target, the address of a ludo_camera */
    SUPPORT_SLICE_IMAGE,         /* the image, the address of a ludo_rect */
    SUPPORT_READ_PIXELS,         /* the image, where to write the support_view */
    SUPPORT_CREATE_PIXEL_IMAGE,  /* the address of a vec2 */
    SUPPORT_GET_PIXELS,          /* the image, where to write the support_view */
    SUPPORT_RESIZE_IMAGE,        /* the image, the address of a vec2 */
    SUPPORT_DECODE_IMAGE,        /* the image, the bytes, where the `() rescue DecodeError` goes */
    SUPPORT_CREATE_TARGET_IMAGE, /* the address of a vec2 */
    SUPPORT_DRAW_INTO,           /* the image */
    SUPPORT_PLAY,
    SUPPORT_SET_VOICE,
    SUPPORT_STOP,
    SUPPORT_STOP_ALL,
    SUPPORT_GET_VOICE, /* the voice, where the `?$.audio.Voice` goes */
    SUPPORT_CURSOR,
    SUPPORT_SAMPLE_RATE,
    SUPPORT_SECONDS,
    /* What reads the latch takes the call's node last too, because there is none before the first
       frame. */
    SUPPORT_DIRECTION, /* a side, a player, where to write the vec2 */
    SUPPORT_BUTTON_DOWN,
    SUPPORT_BUTTON_PRESSED,
    SUPPORT_BUTTON_RELEASED,
    SUPPORT_CONNECTED, /* a player */
    SUPPORT_GAMEPAD_PRESENT,
    SUPPORT_KEY_DOWN,
    SUPPORT_KEY_PRESSED,
    SUPPORT_KEY_RELEASED,
    SUPPORT_TEXT, /* where to write the support_view */
    SUPPORT_LAST_SOURCE,
    SUPPORT_ANY_PRESSED,
    SUPPORT_POINTER_POSITION, /* where to write the vec2 */
    SUPPORT_POINTER_OVER,
    SUPPORT_POINTER_DOWN,
    SUPPORT_POINTER_PRESSED,
    SUPPORT_POINTER_RELEASED,
    SUPPORT_SCROLL,         /* where to write the vec2 */
    SUPPORT_POINTER_MOTION, /* likewise */
    SUPPORT_SET_CURSOR_VISIBLE,
    SUPPORT_CURSOR_VISIBLE,
    SUPPORT_REQUEST_POINTER_LOCK,
    SUPPORT_RELEASE_POINTER_LOCK,
    SUPPORT_POINTER_LOCKED,
    SUPPORT_SET_KEYBOARD_PLAYER, /* whether there is one, and which */
    SUPPORT_RENDER_SCALE,
    SUPPORT_SET_RENDER_SCALE,
    SUPPORT_STORAGE_WRITE, /* the slot, the text, where the `() rescue WriteError` goes */
    SUPPORT_STORAGE_READ,  /* the slot, where the `?[]u8` goes */
    SUPPORT_LIST_FILES,    /* the folder, where the `usize rescue FileError` goes */
    SUPPORT_LISTED_FILE,   /* the folder, an index, where the `[]u8` goes, the node */
    SUPPORT_READ_FILE,     /* the folder, the path, where the `[]u8 rescue FileError` goes */
    SUPPORT_WRITE_FILE, /* the folder, the path, the bytes, where the `() rescue FileError` goes */
    SUPPORT_FILE_VERSION, /* the folder, the path, where the `u64 rescue FileError` goes */
    SUPPORT_DELETE_FILE,  /* the folder, the path, where the `() rescue FileError` goes */
    SUPPORT_RENAME_FILE,  /* the folder, the path, the new one, where the same goes */
    SUPPORT_DECLARED,     /* an image's, a slot's or the folder's declaration: its id, or NONE */
    SUPPORT_DEFAULT_FONT,
    SUPPORT_DEBUG_IMAGE,
    SUPPORT_TAKE_ROOM,        /* a size and an alignment: the address of a room */
    SUPPORT_GIVE_ROOM,        /* the last one that was taken */
    SUPPORT_PERSIST_KEPT,     /* which `persist`: whether a reload kept its value */
    SUPPORT_PERSIST_CHANGED,  /* which: whether a reload changed its type */
    SUPPORT_PERSIST_DEFAULTS, /* a struct's type, and the address of one with its defaults in it */
    SUPPORT_PERSIST_MADE,     /* which, its initialiser done: a reload may keep some of it */
    /* The two that allocate for a List: whether there was no memory. An item is its size and its
       alignment. */
    SUPPORT_LIST_MAKE, /* where, how many items, the item, whether it is a scratch List */
    SUPPORT_LIST_GROW, /* the List, for how many more, the item */
    /* `format`: BEGIN gives a mark, and END takes it, the view to write to and where to write the
       view of what was written. In between, each piece in order. */
    SUPPORT_TEXT_BEGIN,
    SUPPORT_TEXT_ADD,       /* bytes, and how many */
    SUPPORT_TEXT_ADD_TEXT,  /* the address of a support_view */
    SUPPORT_TEXT_ADD_VALUE, /* the ludo_type_kind it is of, the value */
    SUPPORT_TEXT_END,
    SUPPORT_TEXT_APPEND, /* a TextBuf's bytes, how many it has, its length's address, a view's */
    SUPPORT_NEXT_CHAR,   /* a view's address, and a cursor's, which it moves on */
    SUPPORT_ZERO_BYTES   /* an address, and how many */
} support_which;

enum { SUPPORT_COUNT = SUPPORT_ZERO_BYTES + 1 };

typedef bool support_function(ludo_compiled *run, uint64_t *cells);

typedef struct support_row {
    const char *name; /* in the printed list */
    support_function *function;
} support_row;
extern const support_row ludo_support[SUPPORT_COUNT];

bool ludo_support_fault(ludo_compiled *run, uint64_t *cells);
bool ludo_support_fmod_32(ludo_compiled *run, uint64_t *cells);
bool ludo_support_fmod_64(ludo_compiled *run, uint64_t *cells);
bool ludo_support_cast(ludo_compiled *run, uint64_t *cells);
bool ludo_support_screen(ludo_compiled *run, uint64_t *cells);
bool ludo_support_canvas_size(ludo_compiled *run, uint64_t *cells);
bool ludo_support_canvas_centre(ludo_compiled *run, uint64_t *cells);
bool ludo_support_print(ludo_compiled *run, uint64_t *cells);
bool ludo_support_fill_rect(ludo_compiled *run, uint64_t *cells);
bool ludo_support_fill_ellipse(ludo_compiled *run, uint64_t *cells);
bool ludo_support_stroke_rect(ludo_compiled *run, uint64_t *cells);
bool ludo_support_stroke_line(ludo_compiled *run, uint64_t *cells);
bool ludo_support_stroke_ellipse(ludo_compiled *run, uint64_t *cells);
bool ludo_support_fill_triangle(ludo_compiled *run, uint64_t *cells);
bool ludo_support_stroke_triangle(ludo_compiled *run, uint64_t *cells);
bool ludo_support_stroke_sprite(ludo_compiled *run, uint64_t *cells);
bool ludo_support_fill_sprite(ludo_compiled *run, uint64_t *cells);
bool ludo_support_fill_text(ludo_compiled *run, uint64_t *cells);
bool ludo_support_measure_text(ludo_compiled *run, uint64_t *cells);
bool ludo_support_to_world(ludo_compiled *run, uint64_t *cells);
bool ludo_support_to_logical(ludo_compiled *run, uint64_t *cells);
bool ludo_support_set_camera(ludo_compiled *run, uint64_t *cells);
bool ludo_support_image_size(ludo_compiled *run, uint64_t *cells);
bool ludo_support_image_version(ludo_compiled *run, uint64_t *cells);
bool ludo_support_read_pixels(ludo_compiled *run, uint64_t *cells);
bool ludo_support_slice_image(ludo_compiled *run, uint64_t *cells);
bool ludo_support_create_pixel_image(ludo_compiled *run, uint64_t *cells);
bool ludo_support_get_pixels(ludo_compiled *run, uint64_t *cells);
bool ludo_support_resize_image(ludo_compiled *run, uint64_t *cells);
bool ludo_support_decode_image(ludo_compiled *run, uint64_t *cells);
bool ludo_support_create_target_image(ludo_compiled *run, uint64_t *cells);
bool ludo_support_draw_into(ludo_compiled *run, uint64_t *cells);
bool ludo_support_play(ludo_compiled *run, uint64_t *cells);
bool ludo_support_set_voice(ludo_compiled *run, uint64_t *cells);
bool ludo_support_stop(ludo_compiled *run, uint64_t *cells);
bool ludo_support_stop_all(ludo_compiled *run, uint64_t *cells);
bool ludo_support_get_voice(ludo_compiled *run, uint64_t *cells);
bool ludo_support_cursor(ludo_compiled *run, uint64_t *cells);
bool ludo_support_sample_rate(ludo_compiled *run, uint64_t *cells);
bool ludo_support_seconds(ludo_compiled *run, uint64_t *cells);
bool ludo_support_direction(ludo_compiled *run, uint64_t *cells);
bool ludo_support_button_down(ludo_compiled *run, uint64_t *cells);
bool ludo_support_button_pressed(ludo_compiled *run, uint64_t *cells);
bool ludo_support_button_released(ludo_compiled *run, uint64_t *cells);
bool ludo_support_connected(ludo_compiled *run, uint64_t *cells);
bool ludo_support_gamepad_present(ludo_compiled *run, uint64_t *cells);
bool ludo_support_key_down(ludo_compiled *run, uint64_t *cells);
bool ludo_support_key_pressed(ludo_compiled *run, uint64_t *cells);
bool ludo_support_key_released(ludo_compiled *run, uint64_t *cells);
bool ludo_support_text(ludo_compiled *run, uint64_t *cells);
bool ludo_support_last_source(ludo_compiled *run, uint64_t *cells);
bool ludo_support_any_pressed(ludo_compiled *run, uint64_t *cells);
bool ludo_support_pointer_position(ludo_compiled *run, uint64_t *cells);
bool ludo_support_pointer_over(ludo_compiled *run, uint64_t *cells);
bool ludo_support_pointer_down(ludo_compiled *run, uint64_t *cells);
bool ludo_support_pointer_pressed(ludo_compiled *run, uint64_t *cells);
bool ludo_support_pointer_released(ludo_compiled *run, uint64_t *cells);
bool ludo_support_scroll(ludo_compiled *run, uint64_t *cells);
bool ludo_support_pointer_motion(ludo_compiled *run, uint64_t *cells);
bool ludo_support_set_cursor_visible(ludo_compiled *run, uint64_t *cells);
bool ludo_support_cursor_visible(ludo_compiled *run, uint64_t *cells);
bool ludo_support_request_pointer_lock(ludo_compiled *run, uint64_t *cells);
bool ludo_support_release_pointer_lock(ludo_compiled *run, uint64_t *cells);
bool ludo_support_pointer_locked(ludo_compiled *run, uint64_t *cells);
bool ludo_support_set_keyboard_player(ludo_compiled *run, uint64_t *cells);
bool ludo_support_render_scale(ludo_compiled *run, uint64_t *cells);
bool ludo_support_set_render_scale(ludo_compiled *run, uint64_t *cells);
bool ludo_support_storage_write(ludo_compiled *run, uint64_t *cells);
bool ludo_support_storage_read(ludo_compiled *run, uint64_t *cells);
bool ludo_support_list_files(ludo_compiled *run, uint64_t *cells);
bool ludo_support_listed_file(ludo_compiled *run, uint64_t *cells);
bool ludo_support_read_file(ludo_compiled *run, uint64_t *cells);
bool ludo_support_write_file(ludo_compiled *run, uint64_t *cells);
bool ludo_support_file_version(ludo_compiled *run, uint64_t *cells);
bool ludo_support_delete_file(ludo_compiled *run, uint64_t *cells);
bool ludo_support_rename_file(ludo_compiled *run, uint64_t *cells);
bool ludo_support_declared(ludo_compiled *run, uint64_t *cells);
bool ludo_support_default_font(ludo_compiled *run, uint64_t *cells);
bool ludo_support_debug_image(ludo_compiled *run, uint64_t *cells);
bool ludo_support_take_room(ludo_compiled *run, uint64_t *cells);
bool ludo_support_give_room(ludo_compiled *run, uint64_t *cells);
bool ludo_support_persist_kept(ludo_compiled *run, uint64_t *cells);
bool ludo_support_persist_changed(ludo_compiled *run, uint64_t *cells);
bool ludo_support_persist_defaults(ludo_compiled *run, uint64_t *cells);
bool ludo_support_persist_made(ludo_compiled *run, uint64_t *cells);
bool ludo_support_list_make(ludo_compiled *run, uint64_t *cells);
bool ludo_support_list_grow(ludo_compiled *run, uint64_t *cells);
bool ludo_support_text_begin(ludo_compiled *run, uint64_t *cells);
bool ludo_support_text_add(ludo_compiled *run, uint64_t *cells);
bool ludo_support_text_add_text(ludo_compiled *run, uint64_t *cells);
bool ludo_support_text_add_value(ludo_compiled *run, uint64_t *cells);
bool ludo_support_text_end(ludo_compiled *run, uint64_t *cells);
bool ludo_support_text_append(ludo_compiled *run, uint64_t *cells);
bool ludo_support_next_char(ludo_compiled *run, uint64_t *cells);
bool ludo_support_zero_bytes(ludo_compiled *run, uint64_t *cells);

/* ---- Values as compiled code lays them out (lower_layout.c) --------------------------------
   The facades' structs are their fields in the order of ludo_facade_field, with C's padding. */

/* A `string` and a view. */
typedef struct support_view {
    const void *items;
    uint64_t count;
} support_view;

/* A List (ch3 11). It begins as a view of its items does. */
typedef struct support_list {
    void *items;
    uint64_t count;
    uint64_t room;
    struct heap_block *block; /* the items are in, or NULL for a List that `scratch` holds */
} support_list;

/* kind is a ludo_paint_kind, and value a Color, r lowest, or an image's id. */
typedef struct support_paint {
    uint32_t kind;
    uint32_t value;
} support_paint;

typedef struct support_rect_desc {
    ludo_vec2 position;
    ludo_vec2 size;
    support_paint paint;
    uint8_t blend;
} support_rect_desc; /* an EllipseDesc's too */

typedef struct support_rect_stroke_desc {
    ludo_vec2 position;
    ludo_vec2 size;
    float thickness;
    support_paint paint;
    uint8_t blend;
} support_rect_stroke_desc; /* an EllipseStrokeDesc's too */

typedef struct support_line_desc {
    ludo_vec2 point_a;
    ludo_vec2 point_b;
    float thickness;
    support_paint paint;
    uint8_t blend;
} support_line_desc;

typedef struct support_triangle_desc {
    ludo_vec2 point_a;
    ludo_vec2 point_b;
    ludo_vec2 point_c;
    support_paint paint;
    uint8_t blend;
} support_triangle_desc;

typedef struct support_triangle_stroke_desc {
    ludo_vec2 point_a;
    ludo_vec2 point_b;
    ludo_vec2 point_c;
    float thickness;
    support_paint paint;
    uint8_t blend;
} support_triangle_stroke_desc;

typedef struct support_sprite_desc {
    ludo_vec2 position;
    ludo_vec2 size;
    support_paint paint;
    uint8_t blend;
    uint32_t image;
    ludo_vec2 anchor;
    ludo_vec2 rotation_anchor;
    float angle;
    bool flip_horizontal;
    bool flip_vertical;
} support_sprite_desc;

typedef struct support_sprite_stroke_desc {
    ludo_vec2 position;
    ludo_vec2 size;
    float thickness;
    support_paint paint;
    uint8_t blend;
    uint32_t image;
    ludo_vec2 anchor;
    ludo_vec2 rotation_anchor;
    float angle;
    bool flip_horizontal;
    bool flip_vertical;
} support_sprite_stroke_desc;

typedef struct support_text_desc {
    ludo_vec2 position;
    support_paint paint;
    uint8_t blend;
    ludo_vec2 anchor;
    support_view text;
    uint32_t font;
    float font_size;
} support_text_desc;

typedef struct support_text_metrics {
    float advance;
    ludo_rect bounds;
} support_text_metrics;

typedef struct support_maybe_filter { /* a `?$.audio.FilterType` */
    bool is_there;
    uint8_t value;
} support_maybe_filter;

typedef struct support_maybe_f32 { /* a `?f32` */
    bool is_there;
    float value;
} support_maybe_f32;

typedef struct support_maybe_voice { /* a `?$.audio.Voice` */
    bool is_there;
    uint32_t value;
} support_maybe_voice;

typedef struct support_voice_desc {
    uint8_t waveform;
    float frequency;
    float amplitude;
    float pan;
    float attack;
    float decay;
    float sustain;
    float release;
    float pitch_offset;
    float pitch_time;
    bool looping;
    support_maybe_filter filter;
    float cutoff;
    float resonance;
    float delay;
    support_maybe_f32 hold;
} support_voice_desc;

typedef struct support_voice_patch {
    support_maybe_f32 frequency;
    support_maybe_f32 amplitude;
    support_maybe_f32 pan;
    support_maybe_filter filter;
    support_maybe_f32 cutoff;
    support_maybe_f32 resonance;
} support_voice_patch;

typedef struct support_done { /* a `() rescue E`, where no variant of E has a payload */
    bool failed;
    uint8_t error;
} support_done;

typedef struct support_maybe_view { /* a `?[]u8` */
    bool is_there;
    support_view value;
} support_maybe_view;

typedef struct support_file_number { /* a `usize` or `u64 rescue $.storage.FileError` */
    bool failed;
    union {
        uint64_t value;
        uint8_t error;
    } is;
} support_file_number;

typedef struct support_file_bytes { /* a `[]u8 rescue $.storage.FileError` */
    bool failed;
    union {
        support_view value;
        uint8_t error;
    } is;
} support_file_bytes;

/* ---- Cells ------------------------------------------------------------------------------ */

static inline void *ludo_cell_address(uint64_t cell) { return (void *)(uintptr_t)cell; }

static inline float ludo_cell_f32(uint64_t cell) {
    const uint32_t bits = (uint32_t)cell;
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static inline double ludo_cell_f64(uint64_t cell) {
    double value;
    memcpy(&value, &cell, sizeof value);
    return value;
}

/* An f32's or an f64's value, and 0 for a cell of any other kind. */
static inline double ludo_cell_number(ludo_type_kind kind, uint64_t cell) {
    if (kind == LUDO_TYPE_F32) {
        return (double)ludo_cell_f32(cell);
    }
    return kind == LUDO_TYPE_F64 ? ludo_cell_f64(cell) : 0.0;
}

static inline uint64_t ludo_f32_cell(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static inline uint64_t ludo_f64_cell(double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

#endif
